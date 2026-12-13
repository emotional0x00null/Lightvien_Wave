from PIL import Image
import sys
import os

def convert_to_64x64_ico(input_path, output_path="output_64x64.ico"):
    if not os.path.exists(input_path):
        print(f"Hata: {input_path} dosyası bulunamadı.")
        return
        
    try:
        gorsel = Image.open(input_path)
        # 64x64 boyutuna kayıpsız ölçekleme
        ikon_gorseli = gorsel.resize((64, 64), Image.Resampling.LANCZOS)
        # Sadece tek bir 64x64 katman içeren .ico dosyasını kaydetme
        ikon_gorseli.save(output_path, format="ICO", sizes=[(64, 64)])
        print(f"Başarılı! İşletim sisteminiz için 64x64 .ico dosyası oluşturuldu: {output_path}")
    except Exception as e:
        print(f"Bir hata oluştu: {e}")

if __name__ == '__main__':
    print("Kullanım: scripti çalıştırırken kaynak görsel adını parametre olarak verin veya kodun içini düzenleyin.")
    # Örnek kullanım için varsayılan bir isim kontrolü
    kaynak = "kaynak_gorsel.png"
    if len(sys.argv) > 1:
        kaynak = sys.argv[1]
    convert_to_64x64_ico(kaynak)
