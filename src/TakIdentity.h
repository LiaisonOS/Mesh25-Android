//
// Author : Sylvain Deguire (VA2OPS)
//
#pragma once
#include <QByteArray>
#include <QString>

// Per-device TLS identity for the local TAK-server bridge. Generated with
// libcrypto on first run and stored in the app's private data dir — no key
// ever ships in the APK or the repo. ATAK trusts it by importing the
// mesh25-truststore.p12 this exports to the phone's Downloads (pw atakatak).
namespace TakIdentity {

// Load the identity from app data, generating it on first run.
bool ensure(QString *err = nullptr);

// PEM of the server leaf certificate / its private key / the Mesh25-CA that
// signed it. Empty until ensure() has succeeded. certChainPem() is leaf+CA,
// ready for QSslConfiguration::setLocalCertificateChain.
QByteArray certPem();
QByteArray keyPem();
QByteArray caCertPem();
QByteArray certChainPem();

// Build mesh25-truststore.p12 (cert only, password "atakatak") and place it
// where ATAK's import can find it (public Downloads on Android). Returns the
// user-visible location, or an empty string with *err set.
QString exportTruststore(QString *err = nullptr);

// Build mesh25-client.p12 (password "atakatak"): a throwaway client identity
// signed by this phone's CA, for ATAK's "client certificate" slot. The bridge
// runs VerifyNone, so this cert grants nothing — it only satisfies ATAK's UI.
QString exportClientCert(QString *err = nullptr);

} // namespace TakIdentity
