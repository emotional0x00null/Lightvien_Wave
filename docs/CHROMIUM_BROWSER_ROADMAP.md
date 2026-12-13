# LightOS tarayici plani: LightSurf ve Chromium

## Hedefi ayiralim

LightSurf, LightOS'un yerlesik, hafif tarayicisi. Chromium ise Blink, V8, Skia ve Chromium `base` gibi buyuk bilesenleri olan ayri bir uygulama platformu. LightSurf'u gelistirmek Chromium'u calistirmaya yetmez; Chromium'u calistirmak da bir Linux dagitimi eklemeyi zorunlu kilmaz. Windows Chromium'u Windows API'leriyle calisir. LightOS icin de kendi platform backend'i, sistem API'leri ve grafik/girdi katmani gerekir.

## Bugunku LightOS durumu

- `apps/browser.h`: 4 KiB sayfa metni tutan basit metin gosterici; kucuk HTML sayfalarini satir/isaretleme olarak isler.
- `kernel/net/http.h`: HTTP/1.0 GET ve basit DNS; yalnizca `http://` URL'sini kabul eder. Chunk framing'i sinirli boyutta acilir. HTTPS/TLS yoktur.
- `kernel/net/tcp.h`: tek baglanti, kucuk sabit tampon, akis kontrolu/pencereleme ve yeniden iletim yok. Buyuk veya modern web yanitlari guvenilir degildir.
- `kernel/ring3.h` + `kernel/pm/page_alloc.c`: Multiboot bellek haritasindan 4 KiB fiziksel frame allocator'i; ilk ELF icin ayri CR3, supervisor kernel eslemeleri, user RX/RW-NX sayfalari ve user exception'da sureci bitirme eklendi. Yukleme hala sabit sanal araliga ve tek eszamanli calisan programa bagli; genel VM, scheduler, mmap ve libc yok.
- Ring 3 syscall ABI: seri ciktiya ek olarak `SYS_OPEN`, `SYS_READ`, `SYS_FILE_WRITE`, `SYS_SEEK`, `SYS_CLOSE` VFS taniticilarini sunar; dosya create/truncate/append secenekleri ve kapatmada CandleFS kaydi vardir. Descriptor tablosu ELF calistirmalari arasinda sifirlanir; user buffer erisimi ve izinleri denetlenir. Dizin API, process API, eszamanlilik ve daha buyuk/akimli dosya sistemi henuz yok.
- `userland/liblightos/syscall.h`: syscall numaralarini kernel ile paylasan ilk freestanding C/C++ wrapper basligi; VFS file/console read-write, seek ve exit sarmalayicilari var. `vfs_read_demo.elf` ve `vfs_write_demo.elf` ABI ornegi olarak uretilir ama boot image'a eklenmez/calistirilmaz.
- Uygulamalar kernel'e statik bagli. Genel amacli dinamik kullanici surecleri ve POSIX uyumlu API yok.
- Grafik API'si dogrudan sabit framebuffer uzerine ciziyor; tarayici icin pencere olaylari, buyuk yiginli yuzeyler, GPU/Skia backend'i ve yuksek cozumunurluklu fontlar eksik.
- CandleFS dosya basina 256 KiB ile sinirli; buyuk indirme ve profil/cache depolama icin akimli dosya IO gerekli.

Bu calismada ELF yukleyici butun `PT_LOAD` segmentlerini kopyalamadan once dogruluyor; ilk ELF icin ayrik CR3, 4 KiB izinli user sayfalari, NX veri/stack ve user exception'da sureci sonlandirma kuruyor. Multiboot mmap temelli fiziksel frame allocator'i, VFS file syscall'lari (read/write/create/seek/close), guvenli blok yeniden-kullanimli dosya buyutme ve freestanding C wrapper basligi eklendi. LightSurf HTTP istemcisi sinirli boyutta chunk framing'i aciyor ve sikistirilmis govde istemiyor. Bunlar Chromium calistirmaz; scheduler/thread'ler, genel VM, tam C/C++ runtime, guvenilir TCP ve TLS hala temel engeller.

Bu nedenle su an Chromium'u indirip LightOS'ta acmak mumkun degil. Kernel'in yalnizca Ring 3'e tek fonksiyon gecirebilmesi yeterli bir calisma ortami degil.

## Chromium'a giden gerekli katmanlar

### 1. Kullanici sureci temeli

- Gercek ELF64 program yukleyici ve her uygulamaya ayri adres alani.
- Sayfa tahsis/serbest birakma, kullanici/kernel bellek korumasi, guard page ve mmap benzeri API.
- Kesme zamanlayicisi, baglam degistirme, surec/thread yasam dongusu ve scheduler.
- Hata izolasyonu, sinyal/iptal mekanizmasi ve tanimli syscall ABI.

Chromium cok sayida thread kullanir; simdiki tek seferlik Ring 3 denemesi bu modeli desteklemiyor.

### 2. C/C++ calisma kutuphanesi

- Freestanding kod yerine uygun libc/POSIX yuzeyi: bellek ayirici, dosya taniticilari, saat, thread senkronizasyonu, atomikler, TLS ve dinamik yukleme gereksinimlerinin belirlenmesi.
- Chromium'un LightOS icin `//base` platform portu: dosya/clock/thread/process/socket ve crash servislerini LightOS API'lerine esleme.
- Once kucuk bir C/C++ kullanici uygulamasi ve coklu thread ornegiyle ABI kararliligini gostermek.

Linux dagitimi eklemek yerine bu API'ler LightOS tarafinda gelistirilir. Chromium icin Linux sistem cagri taklidi yazmak da gerekmiyor; dogru yontem yeni platform backend'idir.

### 3. Ag ve guvenlik

- TCP: ACK/pencere yonetimi, yeniden iletim, sirali akim, MTU ve zaman asimi; birden fazla baglanti.
- DNS resolver ve socket API.
- TLS 1.2/1.3, sertifika zinciri/hostname dogrulamasi, guvenilir kok sertifika deposu ve guvenli sistem saati.
- HTTP/1.1 ve HTTP/2 gereksinimleri, redirect, sikistirma, stream halinde govde okuma ve iptal.

HTTPS ve sertifika denetimi olmadan Chromium veya guvenli indirme sunulmamali.

### 4. Dosya, grafik ve giris

- Akimli dosya taniticilari, buyuk dosya destegi, profil/cache icin kullanici dizinleri ve kota/temizlik.
- Pencereleme olay dongusu, klavye/fare olaylari, clipboard ve IME.
- Baslangicta yazilim tabanli Skia cizimi; framebuffer yuzeyleri, font altyapisi ve olcekleme. GPU hizlandirma sonraki asama.
- Ses cikisi, media codec ve video decode ayri servisler olarak eklenir; ilk Chromium acilmasi icin medya ozellikleri zorunlu tutulmaz.

### 5. Chromium portu

- Sabit bir Chromium surumunu sececek, LightOS icin Ozone/display-input backend'i ve `//base` portunu acacak build target.
- V8/JIT icin mimari ozellikler, bellek izinleri (W^X), cache tutarliligi ve CPU ozellik tespiti.
- Sandbox ve site izolasyonu. Bunlar olmadan varsayilan olarak genel internet sayfalari guvenli kabul edilmemeli.
- Derleme/indirme icin buyuk depolama ve RAM profili; mevcut 64 MiB alt siniri Chromium hedefiyle uyumlu degil.

## Uygulama sirasi ve cikis kosullari

1. **Uygulama runtime'i (ilk parcasi eklendi):** fiziksel sayfa allocator'i, ilk ELF icin ayrik CR3, supervisor kernel eslemeleri, 4 KiB W^X sayfalar, user-fault exit ve salt-okunur VFS dosya syscall'lari var. Siradaki: genel ELF64 yukleyici, birden cok address space, yazma/seek/dizin syscall'lari ve surec yasam dongusu. Cikis: birden cok Ring 3 uygulamasi birbirinden korunarak calisir ve kendi VFS dosyalarini yonetebilir.
2. **Scheduler + libc:** timer tabanli thread, mutex/condition, saat ve dosya API'leri. Cikis: libc kullanan cok-threadli mini GUI programi.
3. **Ag 2.0:** saglam TCP/socket/DNS ve dogrulanmis TLS. Cikis: HTTPS sertifika dogrulamasi, parcali transfer ve iptal.
4. **GUI backend:** font, pencere olaylari, buyuk yuzey ve yazilim rasterizer. Cikis: buyuk bir kullanici sureci masaustunde interaktif cizim yapar.
5. **LightSurf'u once gelistir:** HTTP stream/TLS API'sine bagla, HTML parser'i ayir, CSS layout ve JS motoru icin kademeli secim yap. Basit tarayiciyi kullanici surecine tasiyarak katmanlari dogrula.
6. **Chromium:** ancak onceki cikis kosullari tamamlaninca sabit Chromium revizyonunu port et ve tarayici sandbox'ini dogrula.

## Siradaki somut runtime isi

32–48 MiB sabit user sanal araligi gecici. Sonraki adim genel ELF yukleyici ve process/address-space yoneticisi; ardindan timer scheduler/thread, libc, guvenilir ag/TLS ve GUI backend gelecek. Bu cikis kosullari tamamlanmadan Chromium kaynaklarini baglamak calisan bir tarayici saglamaz.
