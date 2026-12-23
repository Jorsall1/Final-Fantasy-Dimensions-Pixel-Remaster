// lang_android.cpp -- the texts only the Android version shows (its Display rows), in the six languages (game/lang.h PhoneText).
// Every character is in the language's font already (src/render/lang_font_*.inc): android/check_lang.py.
//
// This software may be modified and distributed under the terms of the MIT license.
//
// PARITY-FILE: ENHANCEMENT the languages of the Android version's own texts

#include "game/lang.h"

namespace ffd::game::lang {

namespace {

// PARITY: ENHANCEMENT the current language's place in the tables below
size_t At() {
    switch (Current()) {
        case fs::Language::Japanese: return 1;
        case fs::Language::French: return 2;
        case fs::Language::ChineseS: return 3;
        case fs::Language::ChineseT: return 4;
        case fs::Language::Korean: return 5;
        default: return 0;
    }
}

}  // namespace

// PARITY: ENHANCEMENT the Android version's own rows
std::string PhoneText(PhoneMsg id) {
    static const char *const kText[][kPhoneMsgs] = {
        {"Screen Shape", "Full screen", "Full screen: the picture fills the screen. 16:9: the PC's picture in the middle, black around it.",
         "On: each picture waits for the screen. Off: no waiting. On some devices Off changes nothing."},
        {"画面の形", "全画面", "全画面：画面いっぱいに表示します。１６：９：ＰＣと同じ形で表示し、残りは黒になります。",
         "ＯＮ：画面に合わせて表示します。ＯＦＦ：待たずに表示します。機種によってはＯＦＦでも変わりません。"},
        {"Format d'écran", "Plein écran", "Plein écran : l'image remplit l'écran. 16:9 : l'image du PC au milieu, du noir autour.",
         "Oui : chaque image attend l'écran. Non : aucune attente. Sur certains appareils, Non ne change rien."},
        {"画面形状", "全屏", "全屏：画面充满整个屏幕。１６：９：以与ＰＣ相同的形状显示在中间，其余为黑色。",
         "ＯＮ：与屏幕同步显示。ＯＦＦ：不等待。在有的设备上，ＯＦＦ也没有变化。"},
        {"畫面形狀", "全螢幕", "全螢幕：畫面充滿整個螢幕。１６：９：以與ＰＣ相同的形狀顯示在中間，其餘為黑色。",
         "ＯＮ：與螢幕同步顯示。ＯＦＦ：不等待。在有的裝置上，ＯＦＦ也沒有變化。"},
        {"화면 비율", "전체 화면", "전체 화면: 화면을 가득 채웁니다. 16:9: PC와 같은 모양으로 가운데에 표시하고 나머지는 검은색입니다.",
         "ON: 화면에 맞추어 표시합니다. OFF: 기다리지 않습니다. 기기에 따라 OFF로 해도 변하지 않습니다."}};
    return kText[At()][id];
}

// PARITY: ENHANCEMENT the movement page and the change of the active character, told for a controller alone
const char *PhoneHelp(int line) {
    struct Page {
        const char *move[8];    // lines 2 .. 9; 10 .. the page's end stay empty
        int last;               // the page's last line
        const char *active[3];  // lines 61 .. 63 (null: the PC's)
    };
    static const Page kPage[] = {
        {{"The D-pad or the left stick moves your character.", "Hold {dash} to dash in towns and dungeons.",
          "With Always Dash on (Config), holding it walks instead.", "The buttons can be changed in Config's Controls tab.", "", "Walker and Mini Map",
          "The first member of the party's order walks.", "{map}: the mini map normal / large / off."}, 17, {nullptr, "change the order of action.", ""}},
        {{"方向キーか左スティックで移動します。", "街やダンジョンでは{dash}でダッシュします。", "設定の「常にダッシュ」がＯＮのときは逆に歩きます。", "",
          "■歩くキャラクターとミニマップ", "マップでは隊列の一番上のキャラクターが歩きます。", "{map}：ミニマップの標準／拡大／なし", ""}, 15, {"{next}を押すことで", nullptr, nullptr}},
        {{"La croix ou le stick gauche déplace votre personnage.", "Maintenez {dash} pour courir dans les villes", "et les donjons (ou marcher, avec « Toujours courir »).", "",
          "Personnage affiché et radar", "Le premier personnage de la formation est affiché.", "{map} : radar normal / grand / non.", ""}, 17, {nullptr, "(personnage suivant).", ""}},
        {{"用方向键或左摇杆移动角色。", "在城镇和迷宫中，按住{dash}可以奔跑。", "设定的“始终奔跑”为ＯＮ时，按住则改为行走。", "", "■行走的角色和小地图",
          "在地图上行走的是队列中最上方的角色。", "{map}：小地图 标准／放大／关闭", ""}, 15, {"按{next}可以切换操控角色的顺序。", "", ""}},
        {{"用方向鍵或左搖杆移動角色。", "在城鎮和迷宮中，按住{dash}可以奔跑。", "設定的“始終奔跑”為ＯＮ時，按住則改為行走。", "", "■行走的角色和小地圖",
          "在地圖上行走的是隊列中最上方的角色。", "{map}：小地圖 標準／放大／關閉", ""}, 15, {"按{next}可以切換操控角色的順序。", "", ""}},
        {{"방향 버튼, 왼쪽 스틱으로 움직입니다.", "마을과 던전에서는 {dash} 버튼으로 대시합니다.", "\"항상 대시\"가 ON이면 반대로 걷습니다.", "", "■걷는 캐릭터와 미니맵",
          "대열의 맨 위 캐릭터가 걷습니다.", "{map}: 미니맵 보통 / 크게 / 끄기", ""}, 15, {"{next} 버튼을 누르면", "커맨드 입력 순서를 바꿀 수 있습니다.", ""}}};
    const Page &p = kPage[At()];
    if (line >= 2 && line <= 9) return p.move[line - 2];
    if (line >= 10 && line <= p.last) return "";
    return line >= 61 && line <= 63 ? p.active[line - 61] : nullptr;
}

}  // namespace ffd::game::lang
