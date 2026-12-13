set -e
# RSA chain: root -> intermediate -> leaf (SAN IP)
openssl req -x509 -newkey rsa:2048 -nodes -keyout root.key -out root.pem -days 3650 -subj "/CN=LV Test Root" -addext "basicConstraints=critical,CA:TRUE" -sha256 2>/dev/null
openssl req -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -keyout int.key -out int.csr -subj "/CN=LV Test Intermediate" 2>/dev/null
printf "basicConstraints=critical,CA:TRUE\n" > int.ext
openssl x509 -req -in int.csr -CA root.pem -CAkey root.key -CAcreateserial -out int.pem -days 3000 -extfile int.ext -sha384 2>/dev/null
openssl req -newkey rsa:2048 -nodes -keyout leafrsa.key -out leafrsa.csr -subj "/CN=10.0.2.2" 2>/dev/null
printf "subjectAltName=IP:10.0.2.2\n" > leaf.ext
openssl x509 -req -in leafrsa.csr -CA int.pem -CAkey int.key -CAcreateserial -out leafrsa.pem -days 365 -extfile leaf.ext -sha256 2>/dev/null
openssl req -newkey ec -pkeyopt ec_paramgen_curve:secp384r1 -nodes -keyout leafec.key -out leafec.csr -subj "/CN=10.0.2.2" 2>/dev/null
openssl x509 -req -in leafec.csr -CA int.pem -CAkey int.key -CAcreateserial -out leafec.pem -days 365 -extfile leaf.ext -sha256 2>/dev/null
cat leafrsa.pem int.pem > chainrsa.pem; cat leafec.pem int.pem > chainec.pem
mkdir -p www; echo "<html><head><title>LV TLS OK</title></head><body><h1>Hello over TLS</h1><p>$(head -c 3000 /dev/zero | tr '\0' 'x')</p></body></html>" > www/index.html
openssl x509 -in root.pem -outform DER -out root.der
python3 - <<'PY'
d=open("root.der","rb").read()
open("/home/claude/os_src/lrsc/kernel/crypto/testroot.h","w").write("static const uint8_t TEST_ROOT_DER[%d]={%s};\n"%(len(d),",".join(map(str,d))))
PY
