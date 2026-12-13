/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef BYDOC_FORMAT_H
#define BYDOC_FORMAT_H
/*
 * lang/bydoc_format.h — BY-Doc'un hafif biçimlendirme ayrıştırıcısı.
 * ============================================================================
 * DÜRÜST KAPSAM: Bu Word'ün kendisi DEĞİL — Word onlarca yıllık, devasa bir
 * ürün (tablolar, resimler, sayfa düzeni, yazım denetimi, değişiklik takibi,
 * makrolar...). Bu, "Word'e birebir aynı" yerine GERÇEK, ÇALIŞAN bir zengin
 * metin editörü: **kalın**, _altı çizili_ ve # Başlık biçimlendirmesi,
 * düz-metin/Markdown benzeri bir sözdizimiyle YAZARKEN CANLI render edilir.
 *
 * Tasarım kararı: biçimlendirme işaretleri (**, _, "# ") EKRANDAN
 * GİZLENMİYOR, sadece soluk renkte gösteriliyor — bu sayede imleç konumu
 * her zaman ham buffer index'iyle birebir eşleşiyor (Notepad/FireLightEditor
 * ile aynı, kanıtlanmış kalem/imleç mantığı yeniden kullanılabiliyor).
 * Gerçek WYSIWYG (işaretleri tamamen gizleyen) bir görünüm/model ayrımı
 * gerektirirdi — bu, bilinçli olarak v2'ye bırakılan bir sonraki adım.
 *
 * Dosya biçimi: kaydedilen içerik, bu dosyanın ayrıştırdığı DÜZ METİN
 * biçimlendirme sözdizimiyle BİREBİR AYNI — yani .bydoc dosyaları aslında
 * sade, okunabilir metin dosyaları (herhangi bir editörde açılabilir),
 * ayrı bir ikili format icat edilmedi.
 */
#include <stdint.h>

enum BYStyle : uint8_t {
    BY_NORMAL    = 0,
    BY_BOLD      = 1,
    BY_UNDERLINE = 2,
    BY_HEADING   = 4,  /* satır başı "# " ile başlayan satırın tamamı */
    BY_MARKUP    = 8,  /* **, _ işaretlerinin ya da "# " önekinin kendisi — soluk gösterilir */
};

/* codepoints[0..len) için her karaktere bir stil bayrağı kümesi üretir
 * (out[] aynı uzunlukta olmalı). Saf bir fonksiyon — hiçbir global/OS
 * durumuna dokunmaz, bu yüzden host'ta tam olarak test edilebilir. */
static void BYParseFormatting(const unsigned int* cp, int len, uint8_t* out){
    for(int i=0;i<len;i++) out[i]=BY_NORMAL;

    /* 1) Satır başı "# " -> satırın TAMAMI (satır sonuna/len'e kadar) BY_HEADING,
     *    "# " öneki ayrıca BY_MARKUP (soluk) olarak işaretlenir. */
    int line_start=0;
    for(int i=0;i<=len;i++){
        if(i==len || cp[i]=='\n'){
            int ls=line_start, le=i; /* [ls,le) bu satır */
            if(le-ls>=2 && cp[ls]=='#' && cp[ls+1]==' '){
                for(int k=ls;k<le;k++) out[k]=(uint8_t)(out[k]|BY_HEADING);
                out[ls]=(uint8_t)(out[ls]|BY_MARKUP);
                out[ls+1]=(uint8_t)(out[ls+1]|BY_MARKUP);
            }
            line_start=i+1;
        }
    }

    /* 2) **kalın** -> aralarındaki metin BY_BOLD, ** işaretleri BY_MARKUP.
     *    Satır sonunu AŞMAZ (kapanmamış bir ** bir sonraki satıra sarkmaz). */
    for(int i=0;i<len-1;i++){
        if(cp[i]=='*' && cp[i+1]=='*'){
            int j=i+2; int close=-1;
            while(j<len-1 && cp[j]!='\n'){
                if(cp[j]=='*' && cp[j+1]=='*'){ close=j; break; }
                j++;
            }
            if(close>=0){
                out[i]=(uint8_t)(out[i]|BY_MARKUP); out[i+1]=(uint8_t)(out[i+1]|BY_MARKUP);
                for(int k=i+2;k<close;k++) out[k]=(uint8_t)(out[k]|BY_BOLD);
                out[close]=(uint8_t)(out[close]|BY_MARKUP); out[close+1]=(uint8_t)(out[close+1]|BY_MARKUP);
                i=close+1; /* kapanıştan devam et */
            }
        }
    }

    /* 3) _altı çizili_ -> aralarındaki metin BY_UNDERLINE, _ işaretleri BY_MARKUP.
     *    Satır sonunu aşmaz. Kelime-içi alt çizgiyle (bazen kod/tanımlayıcı
     *    isimlerinde kullanılır) karışmaması için en azından bir karakter
     *    aralarında olmasını ister (boş _ _ çiftini atlar). */
    for(int i=0;i<len;i++){
        if(cp[i]=='_'){
            int j=i+1; int close=-1;
            while(j<len && cp[j]!='\n'){
                if(cp[j]=='_' && j>i+1){ close=j; break; }
                j++;
            }
            if(close>=0){
                out[i]=(uint8_t)(out[i]|BY_MARKUP);
                for(int k=i+1;k<close;k++) out[k]=(uint8_t)(out[k]|BY_UNDERLINE);
                out[close]=(uint8_t)(out[close]|BY_MARKUP);
                i=close; /* kapanıştan devam et */
            }
        }
    }
}

#endif
