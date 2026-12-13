#ifndef _myssl_h_
#define _myssl_h_

#if defined(HAVE_SSL) || defined(HAVE_OPENSSL)

#if defined(HAVE_SSL)
#include <gnutls/gnutls.h>
#elif defined(HAVE_OPENSSL)
#include <openssl/crypto.h>
#include <openssl/x509.h>
/* Chunk 7b: X509_check_host()/X509_check_ip() and the
 * X509_CHECK_FLAG_* constants live in x509v3.h. */
#include <openssl/x509v3.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <openssl/opensslv.h>
#endif

/* Chunk 7c (audit S5): the inverted "TRUE 0 / FALSE 1" defines that
 * used to live here are removed.  Nothing in the build consumed them
 * (the only other TRUE/FALSE users are ncurses' own, via term.c, and
 * the never-compiled rijndael reference code), and leaving them in
 * was a landmine for any future code. */

#define CHK_NULL(x) if ((x)==NULL) { say("SSL error - NULL data form server"); return; }
#define CHK_ERR(err, s) if ((err)==-1) { say("SSL prime error - %s", s); return; }
#define CHK_SSL(err) if ((err)==-1) { say("SSL error - %d", err); return; }

#endif /* SSL || HAVE_SSL */

#endif /* _myssl_h_ */
