/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#include "bydoc.h"
#include "../kernel/vfs_persist.h"
#include "../lang/bydoc_format.h"

static uint8_t g_bydoc_style[BYDoc::BUF_SIZE]; /* DrawContent()'in her karede yeniden hesapladığı biçim dizisi */

BYDoc::BYDoc() : Window("",60,50,460,340){
    cursor_pos=0; scroll_y=0; vfs_node=-1; modified=false;
    for(int i=0;i<BUF_SIZE;i++) codepoints[i]=0;
    filename[0]=0;
    SetTitle("BY-Doc");
    const char* sample =
        "# Welcome to BY-Doc\n"
        "This is a **bold** word and this is _underlined_.\n"
        "Type naturally — formatting renders live as you write.\n";
    int i=0; while(sample[i]&&cursor_pos<BUF_SIZE-1){ codepoints[cursor_pos++]=(unsigned char)sample[i]; i++; }
    codepoints[cursor_pos]=0;
}

void BYDoc::RefreshTitle(){
    char tbuf[48]; int k=0;
    const char* pre = modified ? "* BY-Doc - " : "BY-Doc - ";
    while(pre[k]){ tbuf[k]=pre[k]; k++; }
    int m=0; while(filename[m]&&k<46) tbuf[k++]=filename[m++];
    tbuf[k]=0;
    if(filename[0]) SetTitle(tbuf); else SetTitle("BY-Doc");
}

int BYDoc::CountLines(){
    int lines=1;
    for(int i=0;i<cursor_pos;i++) if(codepoints[i]=='\n') lines++;
    return lines;
}
void BYDoc::GetLineCol(int& line,int& col){
    line=1; col=0;
    for(int i=0;i<cursor_pos;i++){ if(codepoints[i]=='\n'){line++;col=0;} else col++; }
}
int BYDoc::LineStart(int pos){
    int s=pos;
    while(s>0 && codepoints[s-1]!='\n') s--;
    return s;
}

/* Buffer'ı [pos, end) aralığını sağa kaydırıp text'i pos'a yerleştirir.
 * Sığmazsa (BUF_SIZE aşılırsa) sessizce hiçbir şey yapmaz — buffer'ı
 * bozmaktansa eklemeyi reddetmek daha güvenli. */
void BYDoc::InsertAt(int pos,const char* text){
    int tlen=0; while(text[tlen]) tlen++;
    int curlen=0; while(codepoints[curlen]) curlen++; /* mevcut toplam uzunluk (cursor_pos ile aynı olmalı ama garanti için tekrar say) */
    if(curlen+tlen>=BUF_SIZE) return;
    for(int i=curlen;i>=pos;i--) codepoints[i+tlen]=codepoints[i];
    for(int i=0;i<tlen;i++) codepoints[pos+i]=(unsigned char)text[i];
    /* NOT: cursor_pos burada DEĞİŞTİRİLMEZ — çağıran taraf (OnClickContent/
     * KeyPressCP) eklenen metnin uzunluğuna göre kendi ayarlıyor, çünkü
     * "imlecin yeni eklenen bloğun neresinde duracağı" çağrı bağlamına
     * göre değişiyor (ör. Bold'da ortada, Heading'de pos cursor_pos'tan
     * farklı olabiliyor). */
    modified=true;
}

void BYDoc::OpenVfsNode(int idx){
    vfs_node=idx; cursor_pos=0; scroll_y=0; modified=false;
    for(int i=0;i<BUF_SIZE;i++) codepoints[i]=0;
    if(idx<0) return;
    const char* data=g_vfs.GetData(idx);
    int i=0;
    while(data[i]&&i<BUF_SIZE-1){ codepoints[cursor_pos++]=(unsigned char)data[i]; i++; }
    codepoints[cursor_pos]=0;
    /* cursor_pos BURADA SIFIRLANMAZ — bkz. apps/notepad.cpp OpenVfsNode
     * yorumu: bu aynı sınıf hata daha önce Notepad ve FireLightEditor'da
     * bulunup düzeltildi (dosya içeriği buffer'da dururken editörün onu
     * boş sanıp çizmesine yol açıyordu). İmleç, dosya ilk açıldığında
     * metnin sonunda başlar. */
    const char* nm=g_vfs.nodes[idx].name;
    int j=0; while(nm[j]&&j<30){ filename[j]=nm[j]; j++; } filename[j]=0;
    RefreshTitle();
}

static bool by_ends_with(const char* s,const char* suf){
    int n=0; while(s[n]) n++;
    int m=0; while(suf[m]) m++;
    if(n<m) return false;
    for(int i=0;i<m;i++) if(s[n-m+i]!=suf[i]) return false;
    return true;
}

void BYDoc::SaveToVfs(){
    if(vfs_node<0){
        int users=g_vfs.FindChild(0,"Users");
        int def=(users>=0)?g_vfs.FindChild(users,"Default"):0;
        if(def<0) def=0;
        { int docs=g_vfs.FindChild(def,"Documents"); if(docs>=0) def=docs; }
        vfs_node=g_vfs.MkFile(def,"untitled.bydoc","");
        const char* nm="untitled.bydoc";
        int j=0; while(nm[j]&&j<30){filename[j]=nm[j];j++;} filename[j]=0;
    } else if(!by_ends_with(filename,".bydoc")){
        char newname[32]; int j=0;
        while(filename[j]&&j<24){ newname[j]=filename[j]; j++; }
        const char* ext=".bydoc"; int e=0; while(ext[e]) newname[j++]=ext[e++];
        newname[j]=0;
        int users=g_vfs.FindChild(0,"Users");
        int def=(users>=0)?g_vfs.FindChild(users,"Default"):0;
        if(def<0) def=0;
        { int docs=g_vfs.FindChild(def,"Documents"); if(docs>=0) def=docs; }
        vfs_node=g_vfs.MkFile(def,newname,"");
        int k=0; while(newname[k]&&k<30){filename[k]=newname[k];k++;} filename[k]=0;
    }
    /* Dosya formatı: düz metin, biçimlendirme işaretleriyle (**,_,# ) BİRLİKTE
     * kaydedilir — yani buffer'ın kendisi zaten dosya içeriğidir, ayrı bir
     * serileştirme adımına gerek yok (bkz. lang/bydoc_format.h dosya başı). */
    char buf[BUF_SIZE]; int j=0;
    for(int i=0;i<cursor_pos&&j<BUF_SIZE-1;i++){
        unsigned int c=codepoints[i];
        buf[j++]=(c<128)?(char)c:'?';
    }
    buf[j]=0;
    g_vfs.WriteFile(vfs_node,buf);
    if(g_disk.present) vfs_save();
    modified=false;
    RefreshTitle();
}

void BYDoc::DrawContent(){
    /* Araç çubuğu */
    DrawGradientV(x+2,y+26,w-4,18,0xECE9D8,0xD8D4C8);
    DrawRect(x+2,y+43,w-4,1,0xA09888);

    bool canSave=modified;
    DrawGradientV(x+5,y+29,46,14,canSave?0xCCFFCC:0xE0DDD0,canSave?0xAADDAA:0xCCC8C0);
    DrawBevel(x+5,y+29,46,14,true);
    DrawString(x+8,y+32,"Save",canSave?0x006600:0x888880);

    DrawGradientV(x+54,y+29,28,14,0xE0E0FF,0xC8C8EE);
    DrawBevel(x+54,y+29,28,14,true);
    DrawString(x+62,y+32,"B",0x202060);

    DrawGradientV(x+85,y+29,28,14,0xE0FFE0,0xC8EEC8);
    DrawBevel(x+85,y+29,28,14,true);
    DrawString(x+91,y+32,"U",0x206020);

    DrawGradientV(x+116,y+29,46,14,0xFFE8CC,0xEECCA8);
    DrawBevel(x+116,y+29,46,14,true);
    DrawString(x+120,y+32,"Heading",0x603C20);

    if(modified) DrawString(x+w-30,y+32,"*",0xCC0000);

    int ln,col2; GetLineCol(ln,col2);
    char lc[20]; lc[0]='L'; lc[1]='n'; lc[2]=' ';
    int v=ln; char tmp[8]; int ti=0; while(v>0){tmp[ti++]='0'+v%10;v/=10;} if(ti==0)tmp[ti++]='1';
    int j2=3; for(int k=ti-1;k>=0;k--) lc[j2++]=tmp[k];
    lc[j2++]=':'; lc[j2++]='C'; lc[j2++]='o'; lc[j2++]='l'; lc[j2++]=' ';
    v=col2; ti=0; while(v>0){tmp[ti++]='0'+v%10;v/=10;} if(ti==0)tmp[ti++]='0';
    for(int k=ti-1;k>=0;k--) lc[j2++]=tmp[k];
    lc[j2]=0;
    DrawString(x+170,y+32,lc,0x505050);

    DrawRect(x+2,y+44,w-4,h-60,0xFFFFFF); /* kağıt beyazı gövde — bir kelime işlemcisi hissi için */

    int tx=x+10,ty=y+50;
    int max_x=x+w-6, max_y=y+h-20;
    int line_h=14;

    BYParseFormatting(codepoints,cursor_pos,g_bydoc_style);

    int cx2=tx,cy2=ty;
    int cur_draw_line=1;
    for(int i=0;i<cursor_pos;i++){
        unsigned int cp=codepoints[i];
        if(cp=='\n'){
            cx2=tx; cy2+=line_h; cur_draw_line++;
            if(cur_draw_line<=scroll_y) cy2=ty;
            continue;
        }
        if(cur_draw_line>scroll_y && cy2+10<=max_y){
            uint8_t st=g_bydoc_style[i];
            uint32_t col = (st&BY_MARKUP) ? 0xB0B0B0
                         : (st&BY_HEADING) ? 0x1A5FA8
                         : 0x202020;
            if(cp=='\t'){ cx2+=27; continue; }
            DrawCharCP(cx2,cy2,cp,col);
            if((st&BY_BOLD) && !(st&BY_MARKUP)) DrawCharCP(cx2+1,cy2,cp,col); /* sahte-kalın: 1px kaydırarak ikinci kez çiz */
            if((st&BY_HEADING) && !(st&BY_MARKUP)) DrawCharCP(cx2+1,cy2,cp,col); /* başlık da kalın görünsün */
            if((st&BY_UNDERLINE) && !(st&BY_MARKUP)) DrawRect(cx2,cy2+9,8,1,col);
            cx2+=9;
            if(cx2+9>max_x){cx2=tx;cy2+=line_h;cur_draw_line++;}
        }
    }
    if(cy2+10<=max_y && cur_draw_line>scroll_y)
        DrawRect(cx2,cy2,2,11,0x2060C0);

    DrawGradientV(x+2,y+h-16,w-4,14,0xD8D4C8,0xC8C4B8);
    DrawString(x+6,y+h-14, vfs_node>=0?filename:"[unsaved]", 0x505050);
}

void BYDoc::OnClickContent(int mx,int my){
    if(mx>=x+5&&mx<=x+50&&my>=y+29&&my<=y+42){ SaveToVfs(); return; }
    if(mx>=x+54&&mx<=x+81&&my>=y+29&&my<=y+42){
        InsertAt(cursor_pos,"****"); cursor_pos+=2; /* "**|**" — imleç ortada, direkt yazmaya başla */
        return;
    }
    if(mx>=x+85&&mx<=x+112&&my>=y+29&&my<=y+42){
        InsertAt(cursor_pos,"__"); cursor_pos+=1; /* "_|_" */
        return;
    }
    if(mx>=x+116&&mx<=x+161&&my>=y+29&&my<=y+42){
        int ls=LineStart(cursor_pos);
        InsertAt(ls,"# ");
        cursor_pos+=2; /* imleç, eklenen "# "den sonraki orijinal konumuna kayar */
        return;
    }
}

void BYDoc::KeyPressCP(unsigned int cp){
    if(cp==0x13){ SaveToVfs(); return; } /* Ctrl+S */
    if(cp==0x02){ /* Ctrl+B: Bold */
        InsertAt(cursor_pos,"****"); cursor_pos+=2; return;
    }
    if(cp==0x15){ /* Ctrl+U: Underline (U klavyede 21. harf = 0x15) */
        InsertAt(cursor_pos,"__"); cursor_pos+=1; return;
    }

    if(cp=='\b'){
        if(cursor_pos>0){ codepoints[--cursor_pos]=0; modified=true; }
    } else if(cursor_pos<BUF_SIZE-1){
        codepoints[cursor_pos++]=cp;
        codepoints[cursor_pos]=0;
        modified=true;
    }
    if(modified) RefreshTitle();

    int total=CountLines();
    int visible=(h-80)/14;
    if(total-scroll_y>visible) scroll_y=total-visible;
    if(scroll_y<0) scroll_y=0;
}
