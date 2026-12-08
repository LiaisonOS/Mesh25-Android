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

// PEM of the self-signed server certificate / its private key.
// Empty until ensure() has succeeded.
QByteArray certPem();
QByteArray keyPem();

// Build mesh25-truststore.p12 (cert only, password "atakatak") and place it
// where ATAK's import can find it (public Downloads on Android). Returns the
// user-visible location, or an empty string with *err set.
QString exportTruststore(QString *err = nullptr);

} // namespace TakIdentity
