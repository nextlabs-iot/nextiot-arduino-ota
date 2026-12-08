#pragma once

// Kept for sketches written against 0.1 / 0.2. Since 0.3 the update client checks
// signatures by itself (pinning the server's key on the first update), so new
// sketches do not need this file; NextIoT::setOtaKey() pins a key up front.

#include "NextIoTOtaClient.h"


inline NextIoTOtaClient::SignatureVerifier nextiotEd25519Verifier(
    const char* expectedKeyId,
    const char* publicKeyBase64) {
  const String keyId(expectedKeyId);
  const String publicKey(publicKeyBase64);
  return [keyId, publicKey](
             const String& manifestPayloadBase64,
             const String& signatureBase64,
             const String& signingKeyId) {
    // Fail closed: an unknown key id or an unsigned manifest is rejected.
    return signingKeyId == keyId && nextiotVerifyEd25519(publicKey, manifestPayloadBase64, signatureBase64);
  };
}
