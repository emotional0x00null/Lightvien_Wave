# Lightyear Update: gercek sistem guncelleme tasarimi

## Mevcut durum

LightOS 2.0.0 kernel ve uygulamalari tek `kernel.bin` icinde derliyor. GRUB bu dosyayi ext2 boot bolumunden aciyor. Calisan kernel CandleFS veri bolumune yazabiliyor, ancak ext2 boot bolumunu acip kernel'i degistirecek bir surucuye sahip degil. LightSurf yalnizca HTTP indiriyor; HTTPS/TLS, sunucu kimligi dogrulamasi ve guvenilir paket imza dogrulamasi yok. Bu haliyle agdan indirilen dosyayi otomatik calistirmak guvenli olmaz.

Bu nedenle yalnizca bir Update penceresi eklemek sistemi gercekten guncellemez. Uygulamalar da kernel'e statik bagli oldugu icin dosya gezgininde `kernel.bin` benzeri bir VFS dosyasini degistirmek calisan uygulamalari degistirmez.

## Guncelleme tespiti

Lightyear Update acilista ve kullanici "Check for updates" dediginde imzali bir surum manifestini sorgular. Manifest su alanlari tasir:

- kanal ve surum (`stable`, `2.1.0` gibi)
- minimum bootloader surumu
- hedef mimari ve donanim profili
- paket/parca boyutlari
- her parcanin SHA-256 ozeti
- manifestin guvenilir yayin anahtariyla imzasi

Manifest TLS ile alinmali ve imzasi kernel/UEFI tarafinda gomulu yayin anahtariyla dogrulanmali. TLS sunucu baglantisini korur; paket imzasi ise guncelleme sunucusu veya ag degisse de paketin LightOS yayincisindan geldigini kanitlar.

Ilk uygulanabilir surumde otomatik ag denetimi yerine kullanici imzali `.lup` paketini LightSurf ile indirip `A:\System\Updates` klasorune koyabilir. Fakat bu dosya mevcut CandleFS'in 256 KiB/dosya sinirini asabilecegi icin parcali depolama ve akimli SHA-256 eklenmelidir. HTTP ile sessizce indirilip kurulmamali.

## Guvenli kurulum ve acilis animasyonu

1. Lightyear Update paketi dogrular; surum, bos alan, hedef slot ve uyumlulugu kontrol eder.
2. Paket calisan kernel/boot dosyasinin ustune yazilmaz. UEFI FAT bolumunde A/B kernel slotlari kullanilir; yeni cekirdek etkin olmayan slota yazilir.
3. Yeniden baslatmada EDK2 `LightOSLoader.efi`, guncelleme-islemi bayragini gorup mevcut `splash.bin` animasyonunu ve "LightOS guncelleniyor" durumunu gosterir.
4. Loader CandleFS'deki bekleyen paketi blok aygiti uzerinden okur, imzayi ve SHA-256 degerlerini tekrar denetler; parcalari gercekten yazilan byte sayisina gore ilerleme gosterek FAT slotuna yazar.
5. Yalnizca butun dosyalar dogrulaninca yeni slot aktif edilir. GRUB, ESP'deki aktif-slot kaydina gore A veya B kernelini acar. Kurulum kesilirse onceki slot acik kalir.
6. Yeni kernel acildiginda basarili acilis isaretini kaydeder. Bir sonraki acilista bu isaret yoksa loader onceki slota geri doner.

Animasyon hem indirme/hazirlik sirasinda LightOS masaustunde hem de yeniden baslatmadan sonraki UEFI uygulama sirasinda gorunur. UEFI animasyonu kernel calismadan once cizildigi icin guncellemenin gercek boot asamasini gostermek icin loader tarafinda islem durumu ve A/B slot yazma mantigi gerekir.

## Uygulama sirasi

1. Kernel imajini ext2'den ESP'deki A/B slotlarina tasiyip GRUB secimini degistir.
2. EDK2 loader'a CandleFS paket okuyucu, imza/hash denetimi, ESP'ye gecici dosya yazimi ve atomik slot secimi ekle.
3. Kernel'e akimli TLS, SHA-256 ve imzali manifest denetimi ekle; buyuk paketleri parcali indir.
4. Lightyear Update penceresini uygulama listesine ekle; surum kontrolu, indirme, yeniden baslatma ve durum gunlugunu bu API'ye bagla.
5. Basarisiz/yarim yazim, enerji kesintisi ve eski slota geri donus senaryolarini QEMU'da dogrula.

Bu altyapi tamamlanmadan Lightyear Update'i calisir sistem guncelleyicisi gibi gostermek yaniltici olur. Once boot slotlari ve EDK2 guncelleme asamasi kurulmalidir.
