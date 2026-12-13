/* Copyright © 2026 exaspot™ Lightvien™.  All Rights Reserved. */
/* litehtml document_container backed by kernel drawing callbacks. */
#include "lh_engine.h"
#include <litehtml.h>
#include <string>
#include <memory>
using namespace litehtml;

extern "C" { extern void (*__init_array_start[])(void); extern void (*__init_array_end[])(void); }
extern "C" void rt_ctor_phase(int); extern "C" unsigned long rt_boot_used(void);
extern "C" void lh_run_ctors(void){ rt_ctor_phase(1); for(auto p=__init_array_start;p<__init_array_end;p++) (*p)(); rt_ctor_phase(0); }

struct LhPage : public document_container {
    LhOps ops; std::string base, title, href; std::shared_ptr<document> doc; int vw=800, vh=600; int cx=0,cy=0,cw=0,ch=0;
    /* font handle: size<<1 | bold */
    uint_ptr create_font(const font_description& d,const document*,font_metrics* fm) override {
        int sz=(int)(float)d.size; if(sz<6) sz=6; if(sz>96) sz=96; int b=d.weight>=600;
        int h=ops.font_h(sz,b); fm->font_size=sz; fm->height=h; fm->ascent=h*4/5; fm->descent=h-h*4/5;
        fm->x_height=ops.text_w("x",sz,b)? h/2:h/2; fm->ch_width=ops.text_w("0",sz,b);
        fm->line_height=h; fm->sub_shift=h/5; fm->super_shift=h/3;
        fm->draw_spaces=true;
        return (uint_ptr)(((size_t)sz<<1)|b)+1;
    }
    void delete_font(uint_ptr) override {}
    pixel_t text_width(const char* t,uint_ptr f) override { size_t v=f-1; return ops.text_w(t,(int)(v>>1),(int)(v&1)); }
    void draw_text(uint_ptr,const char* t,uint_ptr f,web_color c,const position& p,const clipping*) override {
        size_t v=f-1; ops.text((int)p.x,(int)p.y,t,(int)(v>>1),(int)(v&1),(c.red<<16)|(c.green<<8)|c.blue,0);
    }
    pixel_t pt_to_px(float pt) const override { return pt*96.0f/72.0f; }
    pixel_t get_default_font_size() const override { return 16; }
    const char* get_default_font_name() const override { return "sans"; }
    void draw_list_marker(uint_ptr,const list_marker& m,const clipping*) override {
        uint32_t col=(m.color.red<<16)|(m.color.green<<8)|m.color.blue; int x=(int)m.pos.x,y=(int)m.pos.y,w=(int)m.pos.width,h=(int)m.pos.height;
        if(m.marker_type==list_style_type_decimal){ char b[16]; snprintf(b,sizeof b,"%d.",m.index); size_t v=m.font-1; ops.text(x-ops.text_w(b,(int)(v>>1),(int)(v&1))+w,y,b,(int)(v>>1),(int)(v&1),col,0); }
        else { int s=w<h?w:h; if(s<4) s=4; ops.rect(x+(w-s)/2,y+(h-s)/2,s,s,col); }
    }
    uint_ptr load_image(const std::string& src,const std::string& b,bool) override { return (uint_ptr)ops.load_img(src.c_str(),(b.empty()?base:b).c_str()); }
    void get_image_size(uint_ptr id,size& sz) override { int w=0,h=0; if(id) ops.img_size((int)id,&w,&h); sz.width=w; sz.height=h; }
    void draw_image(uint_ptr,const background_layer& l,uint_ptr id,const clipping*) override {
        if(!id) return; ops.set_clip((int)l.clip_box.x,(int)l.clip_box.y,(int)l.clip_box.width,(int)l.clip_box.height);
        ops.img((int)id,(int)l.origin_box.x,(int)l.origin_box.y,(int)l.origin_box.width,(int)l.origin_box.height); resetclip(); }
    void resetclip(){ ops.set_clip(cx,cy,cw,ch); }
    void draw_solid_fill(uint_ptr,const background_layer& l,const web_color& c,const clipping*) override {
        if(c.alpha==0) return; ops.rect((int)l.clip_box.x,(int)l.clip_box.y,(int)l.clip_box.width,(int)l.clip_box.height,(c.red<<16)|(c.green<<8)|c.blue); }
    void draw_linear_gradient(uint_ptr,const background_layer&,const background_layer::linear_gradient&,const clipping*) override {}
    void draw_radial_gradient(uint_ptr,const background_layer&,const background_layer::radial_gradient&,const clipping*) override {}
    void draw_conic_gradient(uint_ptr,const background_layer&,const background_layer::conic_gradient&,const clipping*) override {}
    void draw_borders(uint_ptr,const borders& b,const position& p,bool,const clipping*) override {
        auto vis=[](const border& s){ return (float)s.width>0 && s.style>border_style_hidden && s.color.alpha; };
        auto C=[](const border& s){ return (uint32_t)((s.color.red<<16)|(s.color.green<<8)|s.color.blue); };
        int x=(int)p.x,y=(int)p.y,w=(int)p.width,h=(int)p.height;
        if(vis(b.top)) ops.rect(x,y,w,(int)b.top.width,C(b.top));
        if(vis(b.bottom)) ops.rect(x,y+h-(int)b.bottom.width,w,(int)b.bottom.width,C(b.bottom));
        if(vis(b.left)) ops.rect(x,y,(int)b.left.width,h,C(b.left));
        if(vis(b.right)) ops.rect(x+w-(int)b.right.width,y,(int)b.right.width,h,C(b.right));
    }
    void draw_combobox_marker(uint_ptr,const position& p,const web_color& c,const clipping*) override {
        ops.rect((int)p.x+(int)p.width/2-3,(int)p.y+(int)p.height/2-1,7,2,(c.red<<16)|(c.green<<8)|c.blue); }
    void draw_checkbox_marker(uint_ptr,const position& p,const web_color& c,const clipping*) override {
        ops.rect((int)p.x+2,(int)p.y+2,(int)p.width-4,(int)p.height-4,(c.red<<16)|(c.green<<8)|c.blue); }
    void set_caption(const char* c) override { title=c?c:""; }
    void set_base_url(const char* u) override { if(u&&*u) base=u; }
    void link(const std::shared_ptr<document>&,const element::ptr&) override {}
    void on_anchor_click(const char* url,const element::ptr&) override { href=url?url:""; }
    void on_mouse_event(const element::ptr&,mouse_event) override {}
    void set_cursor(const char*) override {}
    void transform_text(std::string& t,text_transform tt) override {
        if(tt==text_transform_uppercase){ for(auto& c:t) if(c>='a'&&c<='z') c-=32; }
        else if(tt==text_transform_lowercase){ for(auto& c:t) if(c>='A'&&c<='Z') c+=32; }
        else if(tt==text_transform_capitalize){ bool st=true; for(auto& c:t){ if(st&&c>='a'&&c<='z') c-=32; st=(c==' '); } }
    }
    void import_css(std::string& text,const std::string& url,std::string& baseurl) override {
        static char buf[96*1024]; char nb[512]; int n=ops.fetch(url.c_str(),(baseurl.empty()?base:baseurl).c_str(),buf,sizeof buf-1,nb,sizeof nb);
        if(n>0){ text.assign(buf,n); baseurl=nb; }
    }
    void get_viewport(position& v) const override { v.x=0; v.y=0; v.width=vw; v.height=vh; }
    element::ptr create_element(const char*,const string_map&,const std::shared_ptr<document>&) override { return nullptr; }
    void get_media_features(media_features& m) const override {
        m.type=media_type_screen; m.width=vw; m.height=vh; m.device_width=1024; m.device_height=768; m.color=8; m.resolution=96;
        m.hover=media_hover_hover; m.any_hover=media_hover_hover; m.pointer=media_pointer_fine; m.any_pointer=media_pointer_fine; }
    void get_language(std::string& l,std::string& c) const override { l="en"; c="en-US"; }
};

extern "C" { int rt_arena_ready(void); void rt_arena_reset(void); void rt_arena_release(void); void** rt_oom_buf(void); void rt_oom_arm(int); }
extern "C" {
LhPage* lh_open_inner(const char* html,const char* base_url,int width,int vh,const LhOps* ops){
    LhPage* p=new LhPage(); p->ops=*ops; p->base=base_url?base_url:""; p->vw=width; p->vh=vh;
    p->doc=document::createFromString(html,p);
    if(!p->doc){ delete p; return nullptr; }
    p->doc->render(width); return p;
}
/* Out-of-memory while parsing/laying out aborts the page: the arena only holds engine data, so it is simply reset. */
LhPage* lh_open(const char* html,const char* base_url,int width,int vh,const LhOps* ops){
    if(!rt_arena_ready()) return nullptr;
    if(__builtin_setjmp(rt_oom_buf())){ return nullptr; } /* memory used so far is abandoned (function-local statics may live in the arena, so it is never reset) */
    rt_oom_arm(1); LhPage* p=lh_open_inner(html,base_url,width,vh,ops); rt_oom_arm(0); return p;
}
int lh_height(LhPage* p){ return p&&p->doc? (int)p->doc->height():0; }
int lh_relayout(LhPage* p,int w,int vh){ p->vw=w; p->vh=vh; p->doc->media_changed(); p->doc->render(w); return (int)p->doc->height(); }
void lh_draw(LhPage* p,int ox,int oy,int sy,int vw,int vh){
    p->cx=ox; p->cy=oy; p->cw=vw; p->ch=vh; p->ops.set_clip(ox,oy,vw,vh);
    position clip(ox,oy,vw,vh); p->doc->draw(0,ox,oy-sy,&clip);
}
const char* lh_click(LhPage* p,int x,int y){
    p->href.clear(); std::vector<position> r; auto cb=[&](const position&){};
    p->doc->on_lbutton_down(x,y,x,y,cb); p->doc->on_lbutton_up(x,y,x,y,cb);
    return p->href.empty()?nullptr:p->href.c_str();
}
const char* lh_title(LhPage* p){ return p->title.c_str(); }
void lh_close(LhPage* p){ if(!p) return; p->doc.reset(); delete p; }
}
