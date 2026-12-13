/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#include "firelight_editor.h"
#include "../kernel/vfs_persist.h"

FireLightEditor::FireLightEditor() : Window("",50,40,420,300){
    cursor_pos=0; scroll_y=0; vfs_node=-1; modified=false;
    for(int i=0;i<BUF_SIZE;i++) codepoints[i]=0;
    filename[0]=0;
    run_requested=false; run_source[0]=0; run_status[0]=0;
    ask_luigi_requested=false;
    SetTitle("FireLight Editor");
    /* Yeni kullanıcıya küçük bir başlangıç örneği ver — boş bir editörle
     * dil sözdizimini tahmin etmesini istemiyoruz. */
    const char* sample =
        "#type Terminal\n"
        "let i = 1\n"
        "while i <= 10\n"
        "    print i\n"
        "    let i = i + 1\n"
        "end\n";
    int i=0; while(sample[i]&&cursor_pos<BUF_SIZE-1){ codepoints[cursor_pos++]=(unsigned char)sample[i]; i++; }
    codepoints[cursor_pos]=0;
}

void FireLightEditor::RefreshTitle(){
    char tbuf[48]; int k=0;
    const char* pre = modified ? "* FireLight - " : "FireLight - ";
    while(pre[k]){ tbuf[k]=pre[k]; k++; }
    int m=0; while(filename[m]&&k<46) tbuf[k++]=filename[m++];
    tbuf[k]=0;
    if(filename[0]) SetTitle(tbuf); else SetTitle("FireLight Editor");
}

void FireLightEditor::SetRunStatus(const char* s){
    int i=0; while(s[i]&&i<47){ run_status[i]=s[i]; i++; } run_status[i]=0;
}

void FireLightEditor::OpenVfsNode(int idx){
    vfs_node=idx; cursor_pos=0; scroll_y=0; modified=false; run_status[0]=0;
    for(int i=0;i<BUF_SIZE;i++) codepoints[i]=0;
    if(idx<0) return;
    const char* data=g_vfs.GetData(idx);
    int i=0;
    while(data[i]&&i<BUF_SIZE-1){ codepoints[cursor_pos++]=(unsigned char)data[i]; i++; }
    codepoints[cursor_pos]=0;
    /* cursor_pos burada SIFIRLANMAZ — aynı hata Notepad'de de vardı ve
     * oradan düzeltildi (bkz. apps/notepad.cpp OpenVfsNode yorumu): cursor_pos
     * burada hem imleç konumu hem DrawContent/SaveToVfs'in kullandığı gerçek
     * içerik uzunluğu. 0'a sıfırlamak, dosya içeriği buffer'da dururken
     * editörün onu boş sanıp çizmesine yol açıyordu. */
    const char* nm=g_vfs.nodes[idx].name;
    int j=0; while(nm[j]&&j<30){ filename[j]=nm[j]; j++; } filename[j]=0;
    RefreshTitle();
}

/* .usra uzantısını garanti eder: isim zaten ".usra" ile bitmiyorsa ekler. */
static bool fe_ends_with_usra(const char* s){
    int n=0; while(s[n]) n++;
    return n>=5 && s[n-5]=='.' && s[n-4]=='u' && s[n-3]=='s' && s[n-2]=='r' && s[n-1]=='a';
}

void FireLightEditor::SaveToVfs(){
    if(vfs_node<0){
        int users = g_vfs.FindChild(0,"Users");
        int def   = (users>=0) ? g_vfs.FindChild(users,"Default") : 0;
        if(def<0) def=0;
        { int docs = g_vfs.FindChild(def,"Documents"); if(docs>=0) def=docs; } /* varsayılan kayıt yeri artık Documents */
        vfs_node = g_vfs.MkFile(def,"untitled.usra","");
        const char* nm="untitled.usra";
        int j=0; while(nm[j]&&j<30){ filename[j]=nm[j]; j++; } filename[j]=0;
    } else if(!fe_ends_with_usra(filename)){
        /* kullanıcı adı ".usra" olmadan verdiyse zorla ekle (yeni isimle
         * yeniden oluştur; eski düğümü olduğu gibi bırakıyoruz) */
        char newname[32]; int j=0;
        while(filename[j]&&j<26){ newname[j]=filename[j]; j++; }
        newname[j++]='.'; newname[j++]='u'; newname[j++]='s'; newname[j++]='r'; newname[j++]='a'; newname[j]=0;
        int users = g_vfs.FindChild(0,"Users");
        int def   = (users>=0) ? g_vfs.FindChild(users,"Default") : 0;
        if(def<0) def=0;
        { int docs = g_vfs.FindChild(def,"Documents"); if(docs>=0) def=docs; } /* varsayılan kayıt yeri artık Documents */
        vfs_node = g_vfs.MkFile(def,newname,"");
        int k=0; while(newname[k]&&k<30){ filename[k]=newname[k]; k++; } filename[k]=0;
    }
    char buf[BUF_SIZE]; int j=0;
    for(int i=0;i<cursor_pos&&j<BUF_SIZE-1;i++){
        unsigned int cp=codepoints[i];
        buf[j++]=(cp<128)?(char)cp:'?';
    }
    buf[j]=0;
    g_vfs.WriteFile(vfs_node,buf);
    if(g_disk.present) vfs_save();
    modified=false;
    RefreshTitle();
}

/* ── Sözdizimi renklendirme ──
 * Tam bir tokenizer değil — lang/firelight.h'nin kendi lexer'ı kadar titiz
 * olmasına gerek yok, sadece ekranda doğru renk için tek geçişlik basit bir
 * tarama. Yorum (//...), string ("..."), sayı, anahtar kelime ve düz metni
 * ayırt eder. Her karakter için bir renk üretir (codepoints[] ile aynı
 * uzunlukta), DrawContent() bunu her karede bir kez hesaplayıp kullanır. */
static const char* const FL_KEYWORDS[] = {
    "let","print","if","else","end","while","and","or","not","true","false",
    "title","clear","rect","pixel","text",0
};
static bool fl_is_keyword(const char* buf,int len){
    for(int k=0;FL_KEYWORDS[k];k++){
        int i=0; while(i<len && FL_KEYWORDS[k][i] && FL_KEYWORDS[k][i]==buf[i]) i++;
        if(i==len && FL_KEYWORDS[k][i]==0) return true;
    }
    return false;
}
static const uint32_t FL_COL_KEYWORD = 0x569CD6; /* mavi */
static const uint32_t FL_COL_STRING  = 0xCE9178; /* turuncu-somon */
static const uint32_t FL_COL_NUMBER  = 0xB5CEA8; /* yesilimsi */
static const uint32_t FL_COL_COMMENT = 0x6A9955; /* koyu yesil */
static const uint32_t FL_COL_HEADER  = 0xC586C0; /* mor — #type satiri */
static const uint32_t FL_COL_DEFAULT = 0xD0D0D0; /* duz metin (eski renk) */

static uint32_t g_fl_edit_colors[FireLightEditor::BUF_SIZE];

static void fl_classify(unsigned int* codepoints,int len,uint32_t* out){
    int i=0;
    bool line_start=true; /* "#type ..." başlığını satır başında yakalamak için */
    while(i<len){
        unsigned int c=codepoints[i];
        if(c=='\n'){ out[i]=FL_COL_DEFAULT; i++; line_start=true; continue; }
        if(c==' '||c=='\t'){ out[i]=FL_COL_DEFAULT; i++; continue; }
        if(line_start && c=='#'){
            int start=i;
            while(i<len && codepoints[i]!='\n') i++;
            for(int k=start;k<i;k++) out[k]=FL_COL_HEADER;
            continue;
        }
        line_start=false;
        if(c=='/' && i+1<len && codepoints[i+1]=='/'){
            int start=i;
            while(i<len && codepoints[i]!='\n') i++;
            for(int k=start;k<i;k++) out[k]=FL_COL_COMMENT;
            continue;
        }
        if(c=='"'){
            int start=i; i++;
            while(i<len && codepoints[i]!='"' && codepoints[i]!='\n') i++;
            if(i<len && codepoints[i]=='"') i++;
            for(int k=start;k<i;k++) out[k]=FL_COL_STRING;
            continue;
        }
        if(c>='0'&&c<='9'){
            int start=i;
            while(i<len && ((codepoints[i]>='0'&&codepoints[i]<='9')||codepoints[i]=='.')) i++;
            for(int k=start;k<i;k++) out[k]=FL_COL_NUMBER;
            continue;
        }
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'){
            int start=i; char word[48]; int wl=0;
            while(i<len && (((codepoints[i]>='a'&&codepoints[i]<='z')||(codepoints[i]>='A'&&codepoints[i]<='Z')||
                             (codepoints[i]>='0'&&codepoints[i]<='9')||codepoints[i]=='_'))){
                if(wl<47) word[wl++]=(char)codepoints[i];
                i++;
            }
            uint32_t col = fl_is_keyword(word,wl) ? FL_COL_KEYWORD : FL_COL_DEFAULT;
            for(int k=start;k<i;k++) out[k]=col;
            continue;
        }
        out[i]=FL_COL_DEFAULT; i++;
    }
}

int FireLightEditor::CountLines(){
    int lines=1;
    for(int i=0;i<cursor_pos;i++) if(codepoints[i]=='\n') lines++;
    return lines;
}
void FireLightEditor::GetLineCol(int& line, int& col){
    line=1; col=0;
    for(int i=0;i<cursor_pos;i++){ if(codepoints[i]=='\n'){line++;col=0;} else col++; }
}

void FireLightEditor::DrawContent(){
    /* Araç çubuğu */
    DrawGradientV(x+2,y+26,w-4,18,0xECE9D8,0xD8D4C8);
    DrawRect(x+2,y+43,w-4,1,0xA09888);

    bool canSave=modified;
    DrawGradientV(x+5,y+29,46,14,canSave?0xCCFFCC:0xE0DDD0,canSave?0xAADDAA:0xCCC8C0);
    DrawBevel(x+5,y+29,46,14,true);
    DrawString(x+8,y+32,"Save",canSave?0x006600:0x888880);

    /* Run düğmesi — her zaman etkin (değişiklik yoksa da script çalıştırılabilir) */
    DrawGradientV(x+54,y+29,42,14,0xCCE0FF,0xAAC8EE);
    DrawBevel(x+54,y+29,42,14,true);
    DrawString(x+58,y+32,"Run",0x003366);

    /* Luigi — FireLight sözdizimi için gerçek, çalışan örnek kod ister
     * (bkz. apps/luigi_kb.h "FIRELIGHT LANGUAGE HELP" konusu). Save/Run ile
     * aynı kompakt etiket tarzı (tek kelime) düğmeye sığsın diye. */
    DrawGradientV(x+99,y+29,46,14,0xD8F0D0,0xB8E0AA);
    DrawBevel(x+99,y+29,46,14,true);
    DrawString(x+104,y+32,"Luigi",0x2A5C1C);

    if(modified) DrawString(x+w-30,y+32,"*",0xCC0000);

    int ln,col2; GetLineCol(ln,col2);
    char lc[20];
    lc[0]='L'; lc[1]='n'; lc[2]=' ';
    int v=ln; char tmp[8]; int ti=0;
    while(v>0){tmp[ti++]='0'+v%10;v/=10;} if(ti==0)tmp[ti++]='1';
    int j2=3; for(int k=ti-1;k>=0;k--) lc[j2++]=tmp[k];
    lc[j2++]=':'; lc[j2++]='C'; lc[j2++]='o'; lc[j2++]='l'; lc[j2++]=' ';
    v=col2; ti=0;
    while(v>0){tmp[ti++]='0'+v%10;v/=10;} if(ti==0)tmp[ti++]='0';
    for(int k=ti-1;k>=0;k--) lc[j2++]=tmp[k];
    lc[j2]=0;
    DrawString(x+150,y+32,lc,0x505050);

    DrawRect(x+2,y+44,w-4,h-46,0x1E1E1E); /* koyu kod editörü arka planı */
    DrawRect(x+2,y+44,24,h-46,0x252525);
    DrawRect(x+26,y+44,1,h-46,0x3A3A3A);

    int tx=x+32,ty=y+50;
    int max_x=x+w-6, max_y=y+h-16;
    int line_h=12;

    int cur_line=1;
    for(int ly=ty;ly<max_y;ly+=line_h){
        if(cur_line-scroll_y>=1){
            char nb[4]; int num=cur_line;
            nb[0]=' '; nb[1]=' '; nb[2]=' '; nb[3]=0;
            if(num<10) nb[2]='0'+num;
            else if(num<100){nb[1]='0'+num/10;nb[2]='0'+num%10;}
            DrawString(x+2,ly-1,nb,0x707070);
        }
        cur_line++;
        if(cur_line>CountLines()+1) break;
    }

    fl_classify(codepoints,cursor_pos,g_fl_edit_colors);

    int cx2=tx,cy2=ty;
    int cur_draw_line=1;
    for(int i=0;i<cursor_pos;i++){
        unsigned int cp=codepoints[i];
        if(cp=='\n'){
            cx2=tx; cy2+=line_h; cur_draw_line++;
            if(cur_draw_line<=scroll_y) cy2=ty;
        } else if(cp=='\t'){
            cx2+=27;
        } else {
            if(cur_draw_line>scroll_y&&cy2+10<=max_y){
                DrawCharCP(cx2,cy2,cp,g_fl_edit_colors[i]);
                cx2+=9;
                if(cx2+9>max_x){cx2=tx;cy2+=line_h;cur_draw_line++;}
            }
        }
    }
    if(cy2+10<=max_y&&cur_draw_line>scroll_y)
        DrawRect(cx2,cy2,2,10,0x4FC3F7);

    /* Durum çubuğu: son çalıştırma durumu varsa onu, yoksa dosya adını göster */
    DrawGradientV(x+2,y+h-14,w-4,12,0xD8D4C8,0xC8C4B8);
    DrawString(x+6,y+h-12, run_status[0]?run_status:(vfs_node>=0?filename:"[unsaved]"), 0x505050);
}

void FireLightEditor::OnClickContent(int mx,int my){
    if(mx>=x+5&&mx<=x+50&&my>=y+29&&my<=y+42){ SaveToVfs(); return; }
    if(mx>=x+99&&mx<=x+145&&my>=y+29&&my<=y+42){
        ask_luigi_requested=true;
        SetRunStatus("asked Luigi...");
        return;
    }
    if(mx>=x+54&&mx<=x+95&&my>=y+29&&my<=y+42){
        /* UTF-32 buffer'ı ASCII kaynak koduna çevirip çalıştırma isteği koy */
        char buf[BUF_SIZE]; int j=0;
        for(int i=0;i<cursor_pos&&j<BUF_SIZE-1;i++){
            unsigned int cp=codepoints[i];
            buf[j++]=(cp<128)?(char)cp:'?';
        }
        buf[j]=0;
        int k=0; while(buf[k]&&k<BUF_SIZE-1){ run_source[k]=buf[k]; k++; } run_source[k]=0;
        run_requested=true;
        SetRunStatus("running...");
        return;
    }
}

void FireLightEditor::KeyPressCP(unsigned int cp){
    if(cp==0x13){ SaveToVfs(); return; } /* Ctrl+S */
    if(cp==0x12){ /* Ctrl+R: Run (notepad'de kullanılmayan bir kontrol kodu) */
        char buf[BUF_SIZE]; int j=0;
        for(int i=0;i<cursor_pos&&j<BUF_SIZE-1;i++){
            unsigned int c2=codepoints[i];
            buf[j++]=(c2<128)?(char)c2:'?';
        }
        buf[j]=0;
        int k=0; while(buf[k]&&k<BUF_SIZE-1){ run_source[k]=buf[k]; k++; } run_source[k]=0;
        run_requested=true;
        SetRunStatus("running...");
        return;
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
    int visible=(h-68)/12;
    if(total-scroll_y>visible) scroll_y=total-visible;
    if(scroll_y<0) scroll_y=0;
}
