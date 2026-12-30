#pragma once

// Short reasons, in Portuguese, for a failed HTTPS connection: the screen
// has two lines for the error and mbedTLS's own texts ("X509 - A fatal
// error occurred, eg the chain is too long or the vrfy callback failed")
// never fit.  The code is what WiFiClientSecure::lastError() returns: an
// mbedTLS error (negative), or -1 for the core's own failures (socket,
// connect or handshake time).  Tested by tests/host/test_ca_bundle.cpp.
namespace net {

inline const char* tlsReason(int code) {
  switch (code) {
    case -0x3000:  // MBEDTLS_ERR_X509_FATAL_ERROR: the bundle check failed
      return "certificado do servidor não reconhecido";
    case -0x2700:  // MBEDTLS_ERR_X509_CERT_VERIFY_FAILED (expired, wrong date)
      return "certificado inválido ou relógio errado";
    case -0x2880:  // MBEDTLS_ERR_X509_ALLOC_FAILED
    case -0x7F00:  // MBEDTLS_ERR_SSL_ALLOC_FAILED
    case -0x0010:  // MBEDTLS_ERR_MPI_ALLOC_FAILED
    case -0x3F80:  // MBEDTLS_ERR_PK_ALLOC_FAILED
    case -0x4D80:  // MBEDTLS_ERR_ECP_ALLOC_FAILED
      return "pouca memória para a conexão segura";
    case -1:       // the core: socket, connect or handshake timeout
    case -0x6800:  // MBEDTLS_ERR_SSL_TIMEOUT
      return "o servidor não respondeu a tempo";
    case -0x7780:  // MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE
      return "o servidor recusou a conexão segura";
    case -0x7880:  // MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY
    case -0x7280:  // MBEDTLS_ERR_SSL_CONN_EOF
    case -0x0050:  // MBEDTLS_ERR_NET_CONN_RESET
    case -0x004C:  // MBEDTLS_ERR_NET_RECV_FAILED
    case -0x004E:  // MBEDTLS_ERR_NET_SEND_FAILED
      return "conexão interrompida";
    case -0x0042:  // MBEDTLS_ERR_NET_SOCKET_FAILED
    case -0x0044:  // MBEDTLS_ERR_NET_CONNECT_FAILED
      return "sem conexão com o servidor";
    case -0x0052:  // MBEDTLS_ERR_NET_UNKNOWN_HOST
      return "servidor não encontrado (DNS)";
    default:
      return nullptr;  // the caller shows the code
  }
}

}  // namespace net
