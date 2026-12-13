/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
/* Calculator — a standalone LightOS program (its own ELF, own address space,
 * own window). Integer arithmetic; click the keys or type on the keyboard. */
#include "../liblightos/gfx.h"

#define COLS 4
#define ROWS 5
static const char* labels[ROWS*COLS]={
    "C","<","%","/",
    "7","8","9","*",
    "4","5","6","-",
    "1","2","3","+",
    "+/-","0","00","="};

static lo_surface S;
static long acc=0, cur=0; static char op=0; static int fresh=1, err=0;
static int pressed=-1; static unsigned long pressed_at=0;

static void press(const char* k);

static unsigned int key_color(const char* k){
    if(k[0]=='C'||k[0]=='<') return 0xB84545;
    if(k[0]=='='&&!k[1]) return 0x2E9E6E;
    if(!k[1] && (k[0]=='/'||k[0]=='*'||k[0]=='-'||k[0]=='+'||k[0]=='%')) return 0xD98A2B;
    return 0x3B424B;
}

static void draw(void){
    lo_rect(&S,0,0,S.w,S.h,0x1E2227);
    lo_rect(&S,10,10,212,48,0x0F1215);
    lo_frame(&S,10,10,212,48,0x3E4650);
    char buf[32];
    if(err) { buf[0]='E';buf[1]='r';buf[2]='r';buf[3]='o';buf[4]='r';buf[5]=0; }
    else lo_itoa(cur,buf);
    int len=lo_strlen(buf);
    lo_text(&S,10+212-8-len*9,10+24,buf,err?0xFF7070:0xEAF2FA);
    if(op && !err){ char o[2]={op,0}; lo_text(&S,16,16,o,0xD98A2B); }
    for(int r=0;r<ROWS;r++) for(int c=0;c<COLS;c++){
        int i=r*COLS+c, x=10+c*54, y=68+r*44;
        unsigned int col=key_color(labels[i]);
        if(i==pressed) col=0xFFFFFF&(col+0x303030);
        lo_rect(&S,x,y,50,40,col);
        lo_frame(&S,x,y,50,40,0x14181C);
        lo_text_center(&S,x+25,y+16,labels[i],0xFFFFFF);
    }
    lo_text(&S,10,S.h-14,"own process - own window",0x5C6670);
    lightos_win_present();
}

static void apply(void){
    if(!op) { acc=cur; return; }
    switch(op){
        case '+': acc+=cur; break;
        case '-': acc-=cur; break;
        case '*': acc*=cur; break;
        case '/': if(cur==0){err=1;} else acc/=cur; break;
        case '%': if(cur==0){err=1;} else acc%=cur; break;
    }
}

static void press(const char* k){
    if(err && k[0]!='C') return;
    if(k[0]=='C'&&!k[1]){ acc=cur=0; op=0; fresh=1; err=0; return; }
    if(k[0]=='<'){ if(!fresh) cur/=10; return; }
    if(k[0]=='+'&&k[1]=='/'){ cur=-cur; return; }
    if(k[0]>='0'&&k[0]<='9'){
        for(int i=0;k[i];i++){
            if(fresh){ cur=0; fresh=0; }
            if(cur<100000000000L) cur=cur*10+(k[i]-'0');
        }
        return;
    }
    if(k[0]=='='&&!k[1]){ apply(); cur=acc; op=0; fresh=1; return; }
    /* binary operator */
    if(op && !fresh) apply(); else acc=cur;
    if(!err) cur=acc;
    op=k[0]; fresh=1;
}

static void press_char(int cp){
    static char one[2]; one[1]=0;
    if(cp>='0'&&cp<='9'){ one[0]=(char)cp; press(one); }
    else if(cp=='+'||cp=='-'||cp=='*'||cp=='/'||cp=='%'){ one[0]=(char)cp; press(one); }
    else if(cp=='='||cp==10||cp==13){ press("="); }
    else if(cp==8||cp==127){ press("<"); }
    else if(cp=='c'||cp=='C'||cp==27){ press("C"); }
}

void _start(void){
    S=lo_window(232,296,"Calculator");
    if(!S.px) lightos_exit(1);
    draw();
    for(;;){
        lightos_event ev;
        long got=lightos_event_wait(&ev,150);     /* blocks: costs no CPU while idle */
        if(got){
            if(ev.type==LIGHTOS_EVT_KEY) press_char(ev.a);
            else if(ev.type==LIGHTOS_EVT_MOUSE_DOWN){
                for(int r=0;r<ROWS;r++) for(int c=0;c<COLS;c++){
                    int x=10+c*54, y=68+r*44;
                    if(ev.a>=x&&ev.a<x+50&&ev.b>=y&&ev.b<y+40){
                        pressed=r*COLS+c; pressed_at=lightos_time_ms();
                        press(labels[pressed]);
                    }
                }
            }
            draw();
        } else if(pressed>=0 && lightos_time_ms()-pressed_at>120){
            pressed=-1; draw();
        }
    }
}
