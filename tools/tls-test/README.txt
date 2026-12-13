TLS self-test (QEMU)
1. bash mk.sh              (creates a test CA + certs; writes kernel/crypto/testroot.h)
2. python3 tlssrv.py &     (HTTPS servers on 8443-8446, plain http: python3 -m http.server 8080 in www/)
3. LIGHTOS_EXTRA_FLAGS="-DLV_TEST_ROOT -DLV_NETTEST" bash build.sh
   Boot in QEMU with default user networking; results appear on the serial log as [nettest] lines.
