import os
import sys
from PIL import Image

def resize_all_icos():
    # Geçerli klasördeki tüm .ico dosyalarını tara
    files = [f for f in os.listdir('.') if f.lower().endswith('.ico')]
    
    if not files:
        print("Klasörde hiç .ico dosyası bulunamadı.")
        return

    # Çıktıların karışmaması için bir klasör oluşturalım
    output_dir = "output_64x64"
    if not os.path.exists(output_dir):
        os.makedirs(output_dir)

    success_count = 0
    for file_name in files:
        # Az önce oluşturulan çıktıları tekrar işlemeyelim
        if "output_64x64" in file_name:
            continue
            
        try:
            with Image.open(file_name) as img:
                # 64x64 boyutuna kayıpsız en yakın filtre ile ölçekle
                resized_img = img.resize((64, 64), Image.Resampling.LANCZOS)
                
                # Yeni dosyayı sadece 64x64 tek katman içerecek şekilde kaydet
                output_path = os.path.join(output_dir, file_name)
                resized_img.save(output_path, format="ICO", sizes=[(64, 64)])
                print(f"Başarılı: {file_name} -> {output_path}")
                success_count += 1
        except Exception as e:
            print(f"Hata ({file_name}): {e}")

    print(f"\nİşlem tamamlandı! Toplam {success_count} adet ikon 64x64 boyutuna getirildi.")
    print(f"Çıktılar '{output_dir}' klasörünün içindedir.")

if __name__ == "__main__":
    resize_all_icos()
