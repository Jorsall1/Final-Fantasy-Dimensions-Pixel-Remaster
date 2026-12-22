// battle_cases.cpp -- the C++ side of tools/parity/emu_battle.py: reads one
// case per stdin line and prints the port's result (battle_formula.cpp).
//   dmg <src_party> <atk> <mult> <src_back> <dst_party> <def> <vit> <pct> <dst_back> <defend> <roll>
//   hit <acc> <eva>
//   timer <speed> <base> <agi>
//   mult <str> <level>
//   bound <atk>
//   magic ... (CalcMagicDmg, see below)
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>

#include <vector>

#include "fs/item_data.h"
#include "game/battle_formula.h"

int main(int argc, char **argv) {
    if (argc > 2 && !std::strcmp(argv[1], "--magic-table")) {  // emu_magic.py: fs::MagicTable vs LoadMagicData
        std::FILE *f = std::fopen(argv[2], "rb");
        if (!f) return 2;
        std::vector<uint8_t> boot;
        for (int c; (c = std::fgetc(f)) != EOF;) boot.push_back(static_cast<uint8_t>(c));
        std::fclose(f);
        ffd::fs::MagicTable t;
        std::string err;
        if (!t.Parse(boot, &err)) return 3;
        for (size_t i = 1; i < t.size(); ++i) {
            const ffd::fs::MagicData *m = t.Get(static_cast<int>(i));
            std::printf("%zu %d %d %d %d %d %d %d %d\n", i, m->school, m->kind, m->source, m->formula, m->power, m->power2,
                        m->element, m->flags);
        }
        return 0;
    }
    if (argc > 3 && !std::strcmp(argv[1], "--btl")) {
        // emu_status.py: cases of u32 op, s32 a1, s32 a2, u8 act[0x840],
        // u8 battle[0x200], u8 member[0x4c4]; out: s32 ret, u8 act[0x840].
        // op 1 CalcElementPoint(a1, a2)  2 CalcRevisionDmg(a1, a2)
        //    3 GetCharacterParam(a1, a2)
        std::FILE *in = std::fopen(argv[2], "rb"), *out = std::fopen(argv[3], "wb");
        if (!in || !out) return 2;
        constexpr size_t kAct = 0x840, kBattle = 0x200, kMember = 0x4c4;
        std::vector<uint8_t> act(kAct), battle(kBattle), member(kMember);
        int32_t hdr[3];
        int n = 0;
        while (std::fread(hdr, 4, 3, in) == 3 && std::fread(act.data(), 1, kAct, in) == kAct &&
               std::fread(battle.data(), 1, kBattle, in) == kBattle && std::fread(member.data(), 1, kMember, in) == kMember) {
            ffd::game::BtlImage b{act.data(), battle.data(), member.data()};
            int32_t ret = 0;
            switch (hdr[0]) {
                case 1: ret = ffd::game::CalcElementPoint(b, hdr[1], hdr[2] != 0); break;
                case 2: ret = ffd::game::CalcRevisionDmg(b, hdr[1], hdr[2] != 0); break;
                case 3: ret = ffd::game::GetCharacterParam(b, hdr[1], hdr[2]); break;
                case 4: {  // SetMemberCondition on member +0x120 / +0x118 (hdr[2] bit 0 set, bit 1 fix)
                    uint32_t cond = static_cast<uint32_t>(member[0x120] | member[0x121] << 8 | member[0x122] << 16) |
                                    static_cast<uint32_t>(member[0x123]) << 24;
                    int hp = static_cast<int32_t>(static_cast<uint32_t>(member[0x118] | member[0x119] << 8 |
                                                                        member[0x11a] << 16) | static_cast<uint32_t>(member[0x11b]) << 24);
                    ffd::game::SetMemberCondition(cond, hp, static_cast<uint32_t>(hdr[1]), hdr[2] & 1, hdr[2] & 2);
                    ret = static_cast<int32_t>(cond);
                    std::memcpy(act.data(), &hp, 4);  // reported through the BTLACT bytes 0..3
                    break;
                }
                default: return 4;
            }
            std::fwrite(&ret, 4, 1, out);
            std::fwrite(act.data(), 1, kAct, out);
            ++n;
        }
        std::fclose(in);
        std::fclose(out);
        std::printf("btl cases: %d\n", n);
        return 0;
    }
    if (argc > 1 && !std::strcmp(argv[1], "--speed")) {  // emu_speed.py: AtbSpeed for config 1..6
        for (int s = 1; s <= 6; ++s) std::printf("%d\n", ffd::game::AtbSpeed(s));
        return 0;
    }
    char kind[16];
    while (std::scanf("%15s", kind) == 1) {
        using namespace ffd::game;
        if (!std::strcmp(kind, "dmg")) {
            int sp, atk, mult, sb, dp, def, vit, pct, db, defend, roll;
            if (std::scanf("%d %d %d %d %d %d %d %d %d %d %d", &sp, &atk, &mult, &sb, &dp, &def, &vit, &pct, &db,
                           &defend, &roll) != 11)
                return 2;
            PhysicalInput in;
            in.src_party = sp != 0;
            in.src_attack = atk;
            in.src_mult = mult;
            in.src_back_row = sb != 0;
            in.dst_party = dp != 0;
            in.dst_defence = def;
            in.dst_vitality = vit;
            in.dst_phys_pct = pct;
            in.dst_back_row = db != 0;
            in.dst_defending = defend != 0;
            std::printf("%d\n", CalcPhysicalDamage(in, roll));
        } else if (!std::strcmp(kind, "hit")) {
            int acc, eva;
            if (std::scanf("%d %d", &acc, &eva) != 2) return 2;
            std::printf("%d\n", PhysicalHitChance(acc, eva));
        } else if (!std::strcmp(kind, "timer")) {
            int s, b, a;
            if (std::scanf("%d %d %d", &s, &b, &a) != 3) return 2;
            std::printf("%d\n", CalcMyTimer(s, b, a));
        } else if (!std::strcmp(kind, "mult")) {
            int st, lv;
            if (std::scanf("%d %d", &st, &lv) != 2) return 2;
            std::printf("%d\n", PartyAttackMult(st, lv));
        } else if (!std::strcmp(kind, "bound")) {
            int atk;
            if (std::scanf("%d", &atk) != 1) return 2;
            std::printf("%d\n", PhysicalRandBound(atk));
        } else if (!std::strcmp(kind, "magic")) {
            // magic <record x8> <src x17> <dst x17> <field_rev> <count>
            //       <present b4 b8 x16> <elem cp_src cp_dst3 cp_dst4 rev rand0 rand1 phys item>
            // -> "<result> <src b8> <src c0> <call log>"
            int r[8], a[17], d[17], fr, tc, t[48], hk[9];
            for (int &v : r) if (std::scanf("%d", &v) != 1) return 2;
            for (int &v : a) if (std::scanf("%d", &v) != 1) return 2;
            for (int &v : d) if (std::scanf("%d", &v) != 1) return 2;
            if (std::scanf("%d %d", &fr, &tc) != 2) return 2;
            for (int &v : t) if (std::scanf("%d", &v) != 1) return 2;
            for (int &v : hk) if (std::scanf("%d", &v) != 1) return 2;
            MagicRecord m{r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]};
            const auto act = [](const int *v) {
                MagicAct x;
                x.exists = v[0], x.side = v[1], x.level = v[2], x.max_hp = v[3], x.hp = v[4], x.mdef = v[5];
                x.b4 = static_cast<uint32_t>(v[6]), x.b8 = static_cast<uint32_t>(v[7]), x.c0 = static_cast<uint32_t>(v[8]);
                x.fixed = v[9], x.fixed_dmg = v[10], x.act_type = v[11], x.item = v[12], x.last_stand = v[13];
                x.elem_pct = v[14], x.dmg_pct = v[15], x.magic_boost = v[16];
                return x;
            };
            MagicAct src = act(a);
            const MagicAct dst = act(d);
            MagicBattle b;
            b.field_rev = fr;
            b.target_count = tc;
            for (int i = 0; i < 16; ++i)
                b.targets[i] = {t[3 * i] != 0, static_cast<uint32_t>(t[3 * i + 1]), static_cast<uint32_t>(t[3 * i + 2])};
            struct Hooks : MagicHooks {
                const int *v;
                int rands = 0;
                std::string log;
                void Log(const char *n, int x) { log += std::string(" ") + n + ":" + std::to_string(x); }
                int CharParam(bool of_src, int k) override {
                    Log(of_src ? "cps" : "cpd", k);
                    return of_src ? v[1] : k == 3 ? v[2] : v[3];
                }
                int ElementPoint(int e) override { Log("elem", e); return v[0]; }
                int Revision(int dmg) override { Log("rev", dmg); return v[4]; }
                int Rand(int n) override { Log("rand", n); return v[5 + std::min(rands++, 1)]; }
                int Physical(int power) override { Log("phys", power); return v[7]; }
                int ItemPower(int item) override { Log("item", item); return v[8]; }
            } h;
            h.v = hk;
            const int res = CalcMagicDamage(m, src, dst, b, h);
            std::printf("%d %d %d%s\n", res, static_cast<int>(src.b8), static_cast<int>(src.c0), h.log.c_str());
        } else {
            return 2;
        }
    }
    return 0;
}
