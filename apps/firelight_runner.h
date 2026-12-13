/* Copyright © 2026 exaspot™ LightOS™.  All Rights Reserved. */
#ifndef FIRELIGHT_RUNNER_H
#define FIRELIGHT_RUNNER_H
#include "../gui.h"
#include "../lang/firelight.h"

/* FireLightRunner — "#type GUI" FireLight script'lerinin penceresi.
 *
 * Script tam olarak BİR KEZ çalışır (lang/firelight.h'nin dosya başı
 * yorumunda açıklandığı gibi: v1'de olay döngüsü/zamanlayıcı yok). Üretilen
 * çizim komutları (clear/rect/pixel/text) interp.draw_cmds[] içine
 * kaydedilir; bu pencere onları sadece KOPYALAR ve her DrawContent()
 * çağrısında (yani her ekran tazelemesinde) aynı listeyi yeniden çizer —
 * script'i tekrar tekrar ÇALIŞTIRMAZ (side-effect'leri/sonsuz döngü riskini
 * tekrarlamamak için kasıtlı tasarım). Bu yüzden v1 FireLight GUI
 * programları "statik bir tuval" üretir — animasyon yoktur, bu bilinen ve
 * dokümante edilmiş bir sonraki adımdır (olay döngüsü desteği). */
class FireLightRunner : public Window {
public:
    firelight::DrawCmd cmds[firelight::MAX_DRAW_CMDS];
    int  cmd_count;
    char source_filename[32]; /* sadece gösterim amaçlı */

    FireLightRunner();
    void DrawContent() override;
    void LoadProgram(const char* win_title, const firelight::DrawCmd* draw_cmds, int draw_count,
                      const char* filename);
};
#endif
