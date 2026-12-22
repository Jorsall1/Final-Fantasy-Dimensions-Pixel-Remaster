"""ability_expect.py -- the Ability page and the Job page's change from the original (Milestone 166, PHASE2.md T33 (g) (3), (e)).

Runs libjniproxy.so under unicorn: LoadBootData (emu_core.boot), GameClass::InitGameData + ReadStartData (the tables and pointers),
then the state a menu visit opened on: the port's field trace (FFD_FIELD_TRACE) hands GameClass's regions over at the test's start
and after every menu visit or battle ("D <offset> <hex>" groups, game/field_scene.cpp TraceHandOver: the party, the bags, the gil,
what the party knows, the member records without their name words); group <k> is written into GameClass. Then the pad's actions, each
as the VERIFIED MenuClass::AbilityFunc / JobFunc do them with the original's own functions:
  A<m>          the Ability page opens on member m: MenuClass::CreateSelectAbilityList(MEMBER_STATUS *) (GameClass::
                CreateMemberSelectAbilityList, SortMemberSelectAbilityList by MenuClass+0x2d0, MakeList_AbilitySetCheck)
  T<m>:<s>:<c>  Confirm on the list's row c with slot s chosen (AbilityFunc 0x3fd6f4): c 0 = remove (ReleaseMemberSlotAbility when the
                slot holds one), else the list's id c-1: refused when IsAbilitySetCheck; IsSetMemberSlotAbility -> SetMemberSlotAbility at
                s, else IsSetMemberSlotAbilityToUpper's slot; then SetMemberEquipStatus + MakeList_AbilitySetCheck (0x3fdc9c)
  L<m>          the page left by Back on member m: GameClass::SetJobStatus (0x3fdd34)
  C<slot>:<m>:<job>   the Job page's change: MenuClass::EquipTakeOffAll(slot), GameClass::ChangeJob(MEMBER_STATUS &, job)
  S<m>          the "optimal equipment" yes: MenuClass::SetEquipStrong(MEMBER_STATUS *)
  STEP 4 (Milestone 167; the port's "menuop:" lines, FFD_MENU_OPS=1, tools/step4_menus.py): Q<f>:<b>:<31 words> the visit's random()
  state (GameClass::Rand hooked on it); P<...> the port's state after the visit (prints "rng: equal" or "rng: differs ...");
  U<id>:<slot>:<all>:<caster> MenuClass::ItemEffect; G<magic>:<slot>:<all>:<caster> MenuClass::UseMagic(magic, true); D<id> the
  discard (AddItem -1 unless +0x26 bit 3); M<a>:<b> the bag's places swapped; O<order> GameClass::SortItem(); E<item>:<part>:<member>
  MenuClass::Equip + SetMemberEquipStatus; R<part>:<member> UnEquip + SetMemberEquipStatus; K<slot> EquipTakeOffAll; X<a>:<b>
  FieldClass::SwapPartyMember; W<member>:<row> the row word; V<id> an item with an event, F<magic>:<caster> a field spell, e / r a piece the full bag refused (FullDialog), Y<old>:<new>:<m> the Ability list's
  sort, Z<part>:<m>:<order> the Equipment list's (MakeSort): both print their list as the port's log does; B<id>:<n> / N<id>:<n> the
  shop's buy / sell at the original's prices (GetItemData +0x14, GetItemSealPrice); J<place>:<n>:<5 values> the memory edit's
  MenuClass::UpdateMemoryParam (M168). Lower case u / g: the port refused it ("refused <op>" must follow).
After each A / T it prints the port's log line ("menu: Ability list: member <m> [ id:setcheck ... ] slots [ ... ]"); at the end, with
<after> (a later group of the same trace), every member record and the bags are compared with the port's after the visit.

usage: ability_expect.py <libjniproxy.so> <main.obb> <field trace> <group k> <spec, comma-separated> [<after group>]
prints: "ability_expect: <line>" per list; "ability_expect: refused <m>:<s>:<c>"; "ability_expect: after: equal (<n> bytes)" or
        "ability_expect: after: <region> differs at +<off> (original <x> / port <y>) ..."
"""
import sys

import emu_core
import obb as obbmod

G = emu_core.GAME
ROSTER = G + 0x1A180
MEMBER = 0x4C4
MENU = G + 0x34460
SELECT = G + 0x21528


def groups(path, with_c):
    """The trace's hand-over groups: [[(offset, bytes), ...], ...] (a group starts at the party's line, GameClass+0x21424); with_c: the
    "C" groups too (the map load's, and FFD_FIELD_TRACE_BYTES's at each change)."""
    out = []
    for l in open(path, errors="replace"):
        f = l.split()
        if len(f) < 2 or f[0] not in (("D", "C") if with_c else ("D",)) or not f[1].startswith("0x"):
            continue
        off = int(f[1], 16)
        if off == 0x21424 or not out:
            out.append([])
        out[-1].append((off, bytes.fromhex(f[2]) if len(f) > 2 else b""))
    return out


def main():
    so, obb_path, trace, k, spec = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]), sys.argv[5]
    after = int(sys.argv[6]) if len(sys.argv) > 6 else None
    gs = groups(trace, k < 0)  # (counted from the end: every group, C ones too -- the last state before a visit)
    k = k + len(gs) if k < 0 else k
    after = after + len(gs) if after is not None and after < 0 else after
    if k >= len(gs) or (after is not None and after >= len(gs)):
        print("ability_expect: the trace has %d hand-over groups (wanted %d / %s)" % (len(gs), k, after))
        return 1
    e = emu_core.Emu(so)
    if e.boot(obb_path) != 1:
        print("ability_expect: LoadBootData failed")
        return 1
    real = obbmod.Obb(obb_path).read("chara_set.dat")

    def load_file(emu):
        from unicorn.arm64_const import UC_ARM64_REG_X1
        ptr = e.alloc(len(real) + 16, real + bytes(16))
        e.uc.reg_write(UC_ARM64_REG_X1, len(real))
        return ptr
    e.hook(e.syms["_ZN14MtxFileManager8LoadFileEPKc"], load_file)
    e.hook(e.syms["_ZN10FieldClass16SetControlMemberEi"], lambda emu: 0)
    e.hook(e.syms["_ZN9GameClass18ReadPlayerJobModelER13MEMBER_STATUSR10MtxAnmCtrliibbib"], lambda emu: 0)
    e.hook(e.syms["_ZN16PaletteCtrlClass12DisposeImageEi"], lambda emu: 0)
    e.stub("_Z12SetFixScreenb", 0)
    name_tbl = e.r64(G + 0x213E0)
    for n in range(24):
        e.w64(name_tbl + 8 * n, e.alloc(0x30))
    e.call("_ZN9GameClass12InitGameDataEv", G)
    e.call("_ZN9GameClass13ReadStartDataEv", G)

    def put(group):
        for off, data in group:
            if off == 0x1A180:  # the records without their first 0x30 bytes (the name words: the Java side's)
                for n in range(len(data) // MEMBER):
                    e.uc.mem_write(ROSTER + MEMBER * n + 0x30, data[MEMBER * n + 0x30:MEMBER * (n + 1)])
            elif off < 0x60000:
                e.uc.mem_write(G + off, data)
    put(gs[k])

    def s16(a):
        v = e.r32(a) & 0xFFFF
        return v - 0x10000 if v & 0x8000 else v

    def line(m):
        rec = ROSTER + MEMBER * m
        n = e.r32(SELECT)
        ids = []
        for i in range(min(n, 0x7F)):
            a = e.r32(SELECT + 4 + 4 * i)
            ids.append(" %d:%d" % (a, e.call("_ZN9GameClass17IsAbilitySetCheckEi", G, a) & 1))
        slots = [" %d" % s16(rec + 0x304 + 2 * i) for i in range(min(max(s16(rec + 0x302), 0), 8))]
        print("ability_expect: menu: Ability list: member %d [%s ] slots [%s ]" % (m, "".join(ids), "".join(slots)))

    built = {}  # (Y: the member whose Ability list this run made)
    rng = []  # (the Q op: the random() state the visit opened with, the port's menu log "menuop: Q...")

    def game_rand(emu):  # GameClass::Rand @ 0x3ec754: (GetRand() & 0x7fffffff) % n, 0 for n == 0 (as emu_ticks.py's)
        n = emu.arg(1) & 0xFFFFFFFF
        n = n - (1 << 32) if n & 0x80000000 else n
        if not rng:
            raise RuntimeError("Rand without the visit's random state (no Q op)")
        return 0 if n == 0 else (rng[0].next() & 0x7FFFFFFF) % abs(n)
    e.hook(0x3EC754, game_rand)

    for o in spec.split(","):
        if not o or o == "-":
            continue
        x = [int(v) for v in o[1:].split(":")]
        if o[0] == "P":  # the port's random() state after the visit (the trace's R line before the hand-over): equal?
            st = rng[0] if rng else None
            print("ability_expect: rng: %s" % ("equal" if st and [st.f, st.b] + list(st.r) == x else "differs (original %s / port %s)" % (
                [st.f, st.b, st.r[st.f]] if st else "no Q", x[:2] + [x[2 + x[0]]])))
            continue
        if o[0] == "Q":
            import emu_ticks
            r = emu_ticks.BionicRandom(1)
            r.f, r.b, r.r = x[0], x[1], x[2:33]
            rng[:] = [r]
            continue
        if o[0] == "A":
            rec = ROSTER + MEMBER * x[0]
            e.call("_ZN9MenuClass23CreateSelectAbilityListEP13MEMBER_STATUS", MENU, rec)
            built["ability"] = x[0]
            line(x[0])
        elif o[0] == "L":  # (Milestone 217) the Ability page left by Back (AbilityFunc 0x3fdd34): GameClass::SetJobStatus(member, false)
            e.call("_ZN9GameClass12SetJobStatusER13MEMBER_STATUSb", G, ROSTER + MEMBER * x[0], 0)
        elif o[0] == "T":
            m, s, c = x
            rec = ROSTER + MEMBER * m
            ok = True
            if c == 0:
                if s16(rec + 0x304 + 2 * s) < 1:
                    ok = False
                else:
                    e.call("_ZN9GameClass24ReleaseMemberSlotAbilityER13MEMBER_STATUSi", G, rec, s)
            else:
                a = e.r32(SELECT + 4 + 4 * (c - 1))
                if e.call("_ZN9GameClass17IsAbilitySetCheckEi", G, a) & 1:
                    ok = False
                elif e.call("_ZN9GameClass22IsSetMemberSlotAbilityER13MEMBER_STATUSii", G, rec, s, a) & 1:
                    e.call("_ZN9GameClass20SetMemberSlotAbilityER13MEMBER_STATUSii", G, rec, s, a)
                else:
                    up = e.call("_ZN9GameClass29IsSetMemberSlotAbilityToUpperER13MEMBER_STATUSii", G, rec, s, a) & 0xFFFFFFFF
                    up = up - (1 << 32) if up & 0x80000000 else up
                    if up < 0 or not (e.call("_ZN9GameClass20SetMemberSlotAbilityER13MEMBER_STATUSii", G, rec, up, a) & 1):
                        ok = False
            if not ok:
                print("ability_expect: refused %d:%d:%d" % (m, s, c))
                continue
            e.call("_ZN9GameClass20SetMemberEquipStatusER13MEMBER_STATUS", G, rec)
            e.call("_ZN9GameClass24MakeList_AbilitySetCheckER13MEMBER_STATUS", G, rec)
            line(m)
        elif o[0] == "C":
            slot, m, job = x
            e.call("_ZN9MenuClass15EquipTakeOffAllEi", MENU, slot)
            e.call("_ZN9GameClass9ChangeJobER13MEMBER_STATUSi", G, ROSTER + MEMBER * m, job)
        elif o[0] == "S":
            e.call("_ZN9MenuClass14SetEquipStrongEP13MEMBER_STATUS", MENU, ROSTER + MEMBER * x[0])
        # STEP 4 (Milestone 167): the Item, Equipment and formation pages' actions, each as the VERIFIED ItemFunc / EquipFunc /
        # FormationFunc do it with the original's own functions (the port's "menuop:" lines, FFD_MENU_OPS=1)
        elif o[0] in "Uu":  # (lower case: the port refused it; the original must too)
            # ItemFunc 0x3ff058 / 0x3fee78: +0x2b4 all, +0x30 target, then MenuClass::ItemEffect(item, slot, id)
            iid, slot, every, by = x
            e.w32(MENU + 0x2B4, every)
            e.w32(MENU + 0x30, slot)
            e.w32(MENU + 0x38, by)
            it = e.call("_ZN9GameClass11GetItemDataEi", G, iid)
            if not (e.call("_ZN9MenuClass10ItemEffectEP9ITEM_DATAii", MENU, it, slot, iid) & 1):
                print("ability_expect: refused %s" % o)
        elif o[0] in "Gg":  # MagicFunc's cast: +0x2b4 all, +0x30 target, +0x38 caster, then MenuClass::UseMagic(magic, true)
            mg, slot, every, by = x
            e.w32(MENU + 0x2B4, every)
            e.w32(MENU + 0x30, slot)
            e.w32(MENU + 0x38, by)
            if not (e.call("_ZN9MenuClass8UseMagicEib", MENU, mg, 1) & 1):
                print("ability_expect: refused %s" % o)
        elif o[0] == "D":  # ItemFunc 0x3fe408 (the discard's yes): AddItem(id, -1) unless the record's +0x26 bit 3 (else ReserveSE 3)
            it = e.call("_ZN9GameClass11GetItemDataEi", G, x[0])
            if x[0] > 0 and it and not (e.r32(it + 0x26) & 8):
                e.call("_ZN9GameClass7AddItemEii", G, x[0], 0xFFFFFFFF)
            else:
                print("ability_expect: refused %s" % o)
        elif o[0] == "M":  # ItemFunc 0x3fe20c: the bag's places a / b swapped ([GameClass+0x25340])
            bag = e.r64(G + 0x25340)
            a, b = e.r32(bag + 4 * x[0]), e.r32(bag + 4 * x[1])
            e.w32(bag + 4 * x[0], b)
            e.w32(bag + 4 * x[1], a)
        elif o[0] == "O":  # ItemFunc 0x3fedb4: GameClass::SortItem() in the order GameClass+0x21420
            e.w32(G + 0x21420, x[0])
            e.call("_ZN9GameClass8SortItemEv", G)
        elif o[0] in "Ee":  # EquipFunc 0x400604: MenuClass::Equip(item, part, member), then SetMemberEquipStatus(member)
            if not (e.call("_ZN9MenuClass5EquipEiii", MENU, x[0], x[1], x[2]) & 1):
                print("ability_expect: refused %s" % o)
            e.call("_ZN9GameClass20SetMemberEquipStatusEi", G, x[2])
        elif o[0] in "Rr":  # EquipFunc 0x400570: MenuClass::UnEquip(part, member), then SetMemberEquipStatus(member)
            if not (e.call("_ZN9MenuClass7UnEquipEii", MENU, x[0], x[1]) & 1):
                print("ability_expect: refused %s" % o)
            e.call("_ZN9GameClass20SetMemberEquipStatusEi", G, x[1])
        elif o[0] == "K":  # EquipFunc's remove-all: MenuClass::EquipTakeOffAll(slot)
            e.call("_ZN9MenuClass15EquipTakeOffAllEi", MENU, x[0])
        elif o[0] == "X":  # FormationFunc (its swap): FieldClass::SwapPartyMember(a, b)
            e.call("_ZN10FieldClass15SwapPartyMemberEii", 0, x[0], x[1])
        elif o[0] == "V":  # (Milestone 168) MenuClass::UseItem 0x403e0c, an item with an event (record +0x1a; CallItemEvent is the field's:
            # the trace's H line, emu_fieldtick): +0x20 bit 5 ends there, bit 4 uses the item up (AddItem -1)
            it = e.call("_ZN9GameClass11GetItemDataEi", G, x[0])
            fl = e.r32(it + 0x20) & 0xFFFF if it else 0
            if not it or not (e.r32(it + 0x1A) & 0xFFFF) or not (fl & 0x20):
                print("ability_expect: refused %s (not an item with an instant event)" % o)
            elif fl & 0x10:
                e.call("_ZN9GameClass7AddItemEii", G, x[0], 0xFFFFFFFF)
        elif o[0] == "F":  # (Milestone 168) MagicFunc 0x3ff258's field spell (GetMgcData +0x3c: CallItemEvent, the trace's H line): the
            # caster pays +0x19 MP (GameClass::AddMagicPoint(slot, -mp)), refused below it
            mg = e.call("_ZN9GameClass10GetMgcDataEi", G, x[0])
            ev, mp = e.r32(mg + 0x3C) & 0xFF, e.r32(mg + 0x19) & 0xFF
            rec = e.call("_ZN9GameClass18GetPartyMemberDataEi", G, x[1])  # (MEMBER_STATUS * of the party slot)
            if not ev or e.r32(rec + 0x11C) < mp:
                print("ability_expect: refused %s" % o)
            else:
                e.call("_ZN9GameClass13AddMagicPointEii", G, x[1], (-mp) & 0xFFFFFFFF)
        elif o[0] == "Y":  # (Milestone 168) AbilityFunc 0x3fd67c, the list's sort: +0x2d0 = new, SortMemberSelectAbilityList(rec, new) on
            # the list the page shows (made with the old order when this run has none yet), MakeList_AbilitySetCheck
            old, new, m = x
            rec = ROSTER + MEMBER * m
            if built.get("ability") != m:
                e.w32(MENU + 0x2D0, old)
                e.call("_ZN9MenuClass23CreateSelectAbilityListEP13MEMBER_STATUS", MENU, rec)
            e.w32(MENU + 0x2D0, new)
            e.call("_ZN9GameClass27SortMemberSelectAbilityListER13MEMBER_STATUSi", G, rec, new)
            e.call("_ZN9GameClass24MakeList_AbilitySetCheckER13MEMBER_STATUS", G, rec)
            built["ability"] = m
            line(m)
        elif o[0] == "Z":  # (Milestone 168) EquipFunc 0x400... L168: MakeSort(part, member, true, g_EquipSortValList[max(0, +0x2d4) + part * 3])
            part, m, order = x
            k = max(0, order) + part * 3
            mode = e.r32(e.syms["_ZN9MenuClass18g_EquipSortValListE"] + 4 * k) if 0 <= k < 15 else 0
            e.w32(MENU + 0x2D4, order)
            e.call("_ZN9MenuClass8MakeSortEiibi", MENU, part, m, 1, mode)
            n = e.r32(G + 0x17650 + 4)
            print("ability_expect: menu: Equip list: member %d part %d [%s ]" % (
                m, part, "".join(" %d" % e.r32(G + 0x17650 + 0x1C + 4 * i) for i in range(min(n, 0x7F)))))
        elif o[0] == "B":  # (Milestone 168) ShopFuncItemBuyItem 0x406...: AddMoney(-(price +0x14 x n)), AddItem(id, n)
            it = e.call("_ZN9GameClass11GetItemDataEi", G, x[0])
            e.call("_ZN9GameClass8AddMoneyEi", G, (-(e.r32(it + 0x14) * x[1])) & 0xFFFFFFFF)
            e.call("_ZN9GameClass7AddItemEii", G, x[0], x[1])
        elif o[0] == "N":  # (Milestone 168) ShopFuncItemSeal* 0x4079a8: AddMoney(GetItemSealPrice x n), AddItem(id, -n)
            it = e.call("_ZN9GameClass11GetItemDataEi", G, x[0])
            price = e.call("_ZN9MenuClass16GetItemSealPriceEP9ITEM_DATA", MENU, it) & 0xFFFFFFFF
            e.call("_ZN9GameClass8AddMoneyEi", G, (price * x[1]) & 0xFFFFFFFF)
            e.call("_ZN9GameClass7AddItemEii", G, x[0], (-x[1]) & 0xFFFFFFFF)
        elif o[0] == "J":  # (Milestone 168) ItemFunc's memory edit, the dialog's yes: MenuClass::UpdateMemoryParam with +0x28 the bag's place,
            # +0x884 the items used, +0x870.. the five stats' additions
            e.w32(MENU + 0x28, x[0])
            e.w32(MENU + 0x884, x[1])
            for k in range(5):
                e.w32(MENU + 0x870 + 4 * k, x[2 + k])
            e.call("_ZN9MenuClass17UpdateMemoryParamEv", MENU)
        elif o[0] == "W":  # FormationFunc's row toggle: the record's +0x134
            e.w32(ROSTER + MEMBER * x[0] + 0x134, x[1])
    if after is not None:
        bad, n = [], 0
        for off, data in gs[after]:
            if off == 0x1A180:
                for m in range(len(data) // MEMBER):
                    got = bytes(e.uc.mem_read(ROSTER + MEMBER * m + 0x30, MEMBER - 0x30))
                    want = data[MEMBER * m + 0x30:MEMBER * (m + 1)]
                    n += len(want)
                    d = [i for i in range(len(want)) if got[i] != want[i]]
                    if d:
                        bad.append("member %d differs at %s (original / port: %s)" % (
                            m, " ".join("+%#x" % (i + 0x30) for i in d[:6]), " ".join("%02x/%02x" % (got[i], want[i]) for i in d[:6])))
            elif off in (0x21734, 0x23534, 0x21488, 0x21424, 0x21428, 0x4DEB4):  # the bags' counts / order, the gil, the party, the fixed stats
                got = bytes(e.uc.mem_read(G + off, len(data)))
                n += len(data)
                # (item 0 -- "no item" -- of the counts: the menu's opening writes it, not modelled here; never a real item)
                d = [i for i in range(len(data)) if got[i] != data[i] and not (off == 0x21734 and i % 0xA00 < 4)]
                if d:
                    bad.append("GameClass+%#x differs at %d bytes (first +%#x)" % (off, len(d), d[0]))
        print("ability_expect: after: %s" % ("equal (%d bytes)" % n if not bad else "; ".join(bad[:4])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
