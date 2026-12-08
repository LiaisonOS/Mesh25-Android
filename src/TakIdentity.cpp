//
// Author : Sylvain Deguire (VA2OPS)
//
#include "TakIdentity.h"

#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QStandardPaths>

#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/pkcs12.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniObject>
#endif

namespace {

QByteArray g_certPem;
QByteArray g_keyPem;

QString dataDir()
{
    QString d = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(d);
    return d;
}
QString certPath() { return dataDir() + "/tak-server.crt"; }
QString keyPath()  { return dataDir() + "/tak-server.key"; }
QString p12Path()  { return dataDir() + "/mesh25-truststore.p12"; }

bool addExt(X509 *cert, int nid, const char *value)
{
    X509V3_CTX ctx;
    X509V3_set_ctx_nodb(&ctx);
    X509V3_set_ctx(&ctx, cert, cert, nullptr, nullptr, 0); // self-signed: issuer = subject
    X509_EXTENSION *ex = X509V3_EXT_conf_nid(nullptr, &ctx, nid, value);
    if (!ex) return false;
    X509_add_ext(cert, ex, -1);
    X509_EXTENSION_free(ex);
    return true;
}

// subjectAltName must cover every address ATAK may dial: same-phone loopback
// always, plus the LAN addresses at generation time for a separate tablet.
QByteArray sanString()
{
    QByteArray san = "DNS:localhost,IP:127.0.0.1";
    const auto addrs = QNetworkInterface::allAddresses();
    for (const QHostAddress &a : addrs)
        if (a.protocol() == QAbstractSocket::IPv4Protocol && !a.isLoopback())
            san += ",IP:" + a.toString().toLatin1();
    return san;
}

bool generate(QString *err)
{
    auto fail = [&](const QString &m) { if (err) *err = m; return false; };

    EVP_PKEY *pkey = EVP_RSA_gen(2048);
    if (!pkey) return fail("RSA keygen failed");

    X509 *cert = X509_new();
    if (!cert) { EVP_PKEY_free(pkey); return fail("X509_new failed"); }

    X509_set_version(cert, 2); // v3

    unsigned char serial[8];
    RAND_bytes(serial, sizeof serial);
    serial[0] &= 0x7F; // keep the serial positive
    BIGNUM *bn = BN_bin2bn(serial, sizeof serial, nullptr);
    BN_to_ASN1_INTEGER(bn, X509_get_serialNumber(cert));
    BN_free(bn);

    X509_gmtime_adj(X509_getm_notBefore(cert), -60L * 60 * 24);        // 1 day back (clock skew)
    X509_gmtime_adj(X509_getm_notAfter(cert), 60L * 60 * 24 * 3650);   // 10 years

    X509_NAME *name = X509_get_subject_name(cert);
    auto add = [&](const char *field, const char *val) {
        X509_NAME_add_entry_by_txt(name, field, MBSTRING_ASC,
                                   reinterpret_cast<const unsigned char *>(val), -1, -1, 0);
    };
    add("C", "CA"); add("O", "LiaisonOS"); add("OU", "Mesh25"); add("CN", "Mesh25-CA");
    X509_set_issuer_name(cert, name); // self-signed

    X509_set_pubkey(cert, pkey);

    // Its own root: the same cert is served by the bridge AND imported into
    // ATAK's truststore, so it must carry CA:TRUE.
    bool ok = addExt(cert, NID_basic_constraints, "critical,CA:TRUE")
           && addExt(cert, NID_key_usage, "digitalSignature,keyEncipherment,keyCertSign")
           && addExt(cert, NID_ext_key_usage, "serverAuth,clientAuth")
           && addExt(cert, NID_subject_key_identifier, "hash")
           && addExt(cert, NID_subject_alt_name, sanString().constData());
    if (!ok || !X509_sign(cert, pkey, EVP_sha256())) {
        X509_free(cert); EVP_PKEY_free(pkey);
        return fail("certificate build/sign failed");
    }

    // PEM out, through memory BIOs so QFile controls paths and permissions.
    auto bioToArray = [](BIO *b) {
        char *p = nullptr; long n = BIO_get_mem_data(b, &p);
        return QByteArray(p, int(n));
    };
    BIO *bc = BIO_new(BIO_s_mem());
    PEM_write_bio_X509(bc, cert);
    g_certPem = bioToArray(bc);
    BIO_free(bc);

    BIO *bk = BIO_new(BIO_s_mem());
    PEM_write_bio_PrivateKey(bk, pkey, nullptr, nullptr, 0, nullptr, nullptr);
    g_keyPem = bioToArray(bk);
    BIO_free(bk);

    X509_free(cert);
    EVP_PKEY_free(pkey);
    if (g_certPem.isEmpty() || g_keyPem.isEmpty()) return fail("PEM encode failed");

    QFile fc(certPath());
    if (!fc.open(QIODevice::WriteOnly | QIODevice::Truncate)) return fail("cannot write " + certPath());
    fc.write(g_certPem); fc.close();

    QFile fk(keyPath());
    if (!fk.open(QIODevice::WriteOnly | QIODevice::Truncate)) return fail("cannot write " + keyPath());
    fk.write(g_keyPem); fk.close();
    fk.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}

} // namespace

namespace TakIdentity {

bool ensure(QString *err)
{
    if (!g_certPem.isEmpty() && !g_keyPem.isEmpty()) return true;
    QFile fc(certPath()), fk(keyPath());
    if (fc.open(QIODevice::ReadOnly) && fk.open(QIODevice::ReadOnly)) {
        g_certPem = fc.readAll();
        g_keyPem = fk.readAll();
        if (!g_certPem.isEmpty() && !g_keyPem.isEmpty()) return true;
        g_certPem.clear(); g_keyPem.clear();
    }
    return generate(err);
}

QByteArray certPem() { return g_certPem; }
QByteArray keyPem()  { return g_keyPem; }

QString exportTruststore(QString *err)
{
    auto fail = [&](const QString &m) { if (err) *err = m; return QString(); };
    if (!ensure(err)) return QString();

    BIO *bc = BIO_new_mem_buf(g_certPem.constData(), g_certPem.size());
    X509 *cert = PEM_read_bio_X509(bc, nullptr, nullptr, nullptr);
    BIO_free(bc);
    if (!cert) return fail("stored certificate unreadable");

    // Cert-only bag (no key), classic SHA1/3DES encoding — the one ATAK's
    // BouncyCastle importer is known to accept.
    STACK_OF(X509) *cas = sk_X509_new_null();
    sk_X509_push(cas, cert);
    PKCS12 *p12 = PKCS12_create("atakatak", "Mesh25-CA", nullptr, nullptr, cas,
                                NID_pbe_WithSHA1And3_Key_TripleDES_CBC,
                                NID_pbe_WithSHA1And3_Key_TripleDES_CBC,
                                PKCS12_DEFAULT_ITER, -1, 0);
    sk_X509_free(cas);
    X509_free(cert);
    if (!p12) return fail("PKCS12_create failed");

    BIO *bp = BIO_new_file(p12Path().toLocal8Bit().constData(), "wb");
    bool wrote = bp && i2d_PKCS12_bio(bp, p12);
    if (bp) BIO_free(bp);
    PKCS12_free(p12);
    if (!wrote) return fail("cannot write " + p12Path());

#ifdef Q_OS_ANDROID
    QJniObject c = QNativeInterface::QAndroidApplication::context();
    QJniObject jSrc  = QJniObject::fromString(p12Path());
    QJniObject jName = QJniObject::fromString("mesh25-truststore.p12");
    QJniObject jMime = QJniObject::fromString("application/x-pkcs12");
    QJniObject res = QJniObject::callStaticObjectMethod(
        "com/liaisonos/mesh25/Mesh25Files", "saveToDownloads",
        "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
        c.object(), jSrc.object<jstring>(), jName.object<jstring>(), jMime.object<jstring>());
    QString out = res.isValid() ? res.toString() : QString();
    if (out.isEmpty()) return fail("Downloads export failed (kept at " + p12Path() + ")");
    return out;
#else
    return p12Path();
#endif
}

} // namespace TakIdentity
