/*
 * SCENES=1 (tests/console.sh), included by console.c: plays the game's cutscenes one after the other, in the story's order.
 *
 * A cutscene belongs to an object of a room: its script waits for something (somebody near, a flag, an explosion), then shows screen
 * layout 55. This goes to the room as the debug menu's "stage select" does, sets the flags the script wants and answers it that what it waits for
 * is so; a switch gets the message that pulling it sends. It ends at the next layout 54 (play). Nothing else in the room gets such an answer.
 * The rooms are not as a player leaves them (which doors are open, what Ico carries), so this is for times, not for how it should look.
 *
 * The log: "SCENE n stage s object o" when it goes to the room, "BEGIN n" and "END n" with the frame, or "NONE n" if none began.
 */
extern int kanbanBootEnd, scpBoyControlReadDisable, seEnvForceClose, enable_game_pause;
extern unsigned int isysCurrentGObj;
extern void gflagInit(void), gflagOn(int), kanbanInit(int), soundDataSegAllClose(int, int), stgmgrForceSwitch(int);
extern void ACTGame_SetActors_Debug(int stage, unsigned char flag);
extern unsigned int isysGObjSearchFromObjLayoutID(int);
extern void ACTSendMailCorrect(unsigned long obj, int mail);

enum { NEAR = 1, AWAY = 2, HAND = 4, SWORD = 8, STICK = 16 }; /* NEAR: at the same place, for scpSekizou(), which asks inside script.c; AWAY: nobody near */
static const struct {
    short stage, object;
    short mail; /* a switch: what pulling it sends */
    short how;
    short flags[9]; /* before the room is loaded; negative: once it runs */
} scenes[] = {
    {41}, /* the opening, up to the first play */
    {40}, /* the dream */
    {3, 116, 0, 0, {5, 6}},
    /* the cage */
    {4, 153, 0, 0, {5, 6, 7}},
    {4, 164, 406, 0, {5, 6, 7, 18}},
    {4, 156, 0, 0, {5, 6, 7, 18, -20}},
    {4, 158, 0, HAND, {18, 20, 21, 23, 25, 26}},
    {4, 161, 0, 0, {18, 20, 21, 23, 25, 27, 28}},
    /* the bridges, the lorry, the chandelier */
    {6, 261}, {6, 249, 0, NEAR},
    {7, 293, 0, AWAY}, {7, 294, 0, 0, {41, -42}},
    {8, 379, 407}, {8, 333, 0, 0, {71}}, {8, 340, 0, 0, {71, 72}}, {8, 370, 408}, {8, 371, 406},
    {9, 458, 0, 0, {-127}}, {9, 459}, {9, 406, 0, 0, {-133}}, {9, 464},
    {10, 526}, {10, 535}, {10, 528}, {10, 533, 406}, {10, 534, 407}, {10, 527, 0, NEAR},
    /* the gate, the grave, the windmill */
    {11, 597}, {11, 555, 0, 0, {137, -145, -146, -147, -148, -149, -150, -151, -152}},
    {13, 775}, {13, 779, 0, 0, {55, -58, -59}},
    {14, 825}, {14, 842, 0, 0, {-70}}, {14, 824, 0, NEAR},
    {15, 951, 407}, {15, 949, 0, NEAR},
    {16, 897}, {16, 887, 0, NEAR},
    {17, 1017, 408}, {17, 999, 0, 0, {287}}, {17, 1012, 406}, {17, 1013, 407}, {17, 1015, 0, NEAR},
    /* the east side and its light */
    {18, 1076}, {18, 1062, 0, 0, {-138}},
    {19, 1167}, {19, 1128}, {19, 1127}, {19, 1131, 406}, {19, 1129, 0, 0, {-177}}, {19, 1130, 0, 0, {-178}},
    {19, 1153, 0, STICK, {-175}}, {19, 1161, 0, 0, {-201, -202}},
    {20, 1210}, {20, 1243}, {20, 1213, 406}, {20, 1214, 407}, {20, 1230, 0, 0, {-178}}, {20, 1231, 0, 0, {-179}},
    {20, 1227, 0, 0, {-184, -185}}, {20, 1228, 0, 0, {-186, -187}},
    {21, 1294, 406}, {21, 1303, 0, 0, {224}},
    /* the waterfall, the sluice, the water tower */
    {22, 1718, 406}, {22, 1720, 407}, {22, 1729, 0, NEAR},
    {23, 1795}, {23, 1799, 406}, {23, 1791}, {23, 1814}, {23, 1816, 0, 0, {113}}, {23, 1824, 407},
    {26, 1645}, {26, 1649}, {26, 1651}, {26, 1650, 408}, {26, 1643, 0, NEAR},
    /* the west side and its light; the gate opens */
    {27, 1359},
    {28, 1412}, {28, 1413}, {28, 1411}, {28, 1435, 406}, {28, 1416, 0, 0, {-250}}, {28, 1417, 0, 0, {-251}}, {28, 1445},
    {29, 1505}, {29, 1524}, {29, 1503, 0, 0, {-261, -262}}, {29, 1504, 0, 0, {-263, -264}}, {29, 1509, 406}, {29, 1510, 407}, {29, 1508, 0, 0, {-252}}, {29, 1515},
    {30, 1573, 406}, {30, 1577}, {30, 1564, 0, 0, {243, 244, 245}},
    {12, 689, 0, 0, {137, 138, 139, 174, 234, 243}}, {12, 704, 0, 0, {137, 138, 139, 140, 174, 234, 243}},
    /* below the castle; not the pipe (32, 1987): Ico must hang on it, or his movement has no object */
    {31, 1856},
    {32, 1992}, {32, 1981}, {32, 1986, 407}, {32, 1989, 406},
    {25, 2042, 407}, {25, 2043, 406},
    {35, 2099}, {35, 2101, 0, SWORD},
    {34, 2083}, {34, 2079, 406}, {34, 2081, 0, 0, {15}},
    /* the sacrifices' room, the queen, the ending */
    {46, 2499}, {46, 2503, 0, 0, {12}}, {46, 2488, 0, 0, {12, 14}}, {46, 2489, 0, 0, {12, 14}}, {46, 2483, 0, 0, {325}},
    {37, 2169}, {37, 2171, 0, 0, {331, 332}}, {37, 2190, 0, 0, {331, 332, 333, 334}},
    {39, 2275},
};
enum { SCENES_ALL = sizeof scenes / sizeof *scenes };
#ifndef SCENES_FROM
#define SCENES_FROM 0
#endif

static int scene = SCENES_FROM - 1, step, stepFrames; /* step 0: off, 1: loading, 2: until it begins, 3: running */
static int asks(void) /* who: 0 somebody else, 1 the scene while it waits, 2 the scene once it runs */
{
    int o = isysCurrentGObj ? *(int *)(unsigned long)(isysCurrentGObj + 8) : 0;
    if (o == 157 || o == 455 || o == 703 || o == 718 || o == 2168 || o == 2189) { /* they load a scene's sound and movements when somebody comes near, or go on with it */
        return step >= 2;
    }
    if (step == 3 && (!scenes[scene].object || scenes[scene].stage != stage_no)) {
        return 2;
    }
    return o && o == scenes[scene].object ? step - 1 : 0;
}

#define ANSWER(type, name, params, given, answer) \
    type __real_##name params; \
    type __wrap_##name params { int who = step ? asks() : 2; return who == 2 ? __real_##name given : who ? (answer) : 0; }
typedef unsigned long O;
#define HOW scenes[scene].how
ANSWER(int, scpTriggerBall, (O a, O b, float r), (a, b, r), !(HOW & AWAY))
ANSWER(int, scpTriggerFloorAttr, (O a, int attr), (a, attr), !((HOW & HAND) && attr == 0x1000000))
ANSWER(int, actEnemyFlagCheckDead, (O a), (a), 1)
ANSWER(unsigned int, scpIsBombExplode, (int a), (a), isysCurrentGObj)
ANSWER(int, scpIsTorchLightOn, (int a), (a), 1)
ANSWER(float, scpGetRotObjectRotCount, (int a), (a), -9)
ANSWER(int, scpIsRotObjectZPlusDirInclude, (int a, int b, int c), (a, b, c), 1)
ANSWER(int, scpIsHangChainOptional, (O a, int b), (a, b), 1)
ANSWER(int, scpGameStat_BoyWeaponkind, (void), (), HOW & STICK ? 4 : 5)
ANSWER(int, GetAttackCheckBoundaryManagerStatus, (O a), (a), 2)
ANSWER(int, InqCapsuleGhostBossEnd, (void), (), 1)
ANSWER(int, InqQueenBarrierExist, (void), (), 0)
ANSWER(int, QueenInqDead, (void), (), 1)
ANSWER(unsigned char, ACTGame_FLAG_TETSUNAGI, (void), (), 1)

void __real_GetRootPosition(float *pos, void *obj);
void __wrap_GetRootPosition(float *pos, void *obj)
{
    __real_GetRootPosition(pos, obj);
    if (step == 2 && (HOW & NEAR) && asks() == 1) {
        pos[0] = pos[1] = pos[2] = 0;
    }
}

/* Always there: it switches itself off after 10 minutes, and without one the game would neither ask for its buttons nor go on. Do not ask the real
 * function: it would forget the kind of controller each time, and the game would never get past setting it up. */
int __real_scePadGetState(int port, int slot);
int __wrap_scePadGetState(int port, int slot) { return port ? __real_scePadGetState(port, slot) : 6; }

/* nobody holds the controller: no vibration */
int __wrap_scePadSetActDirect(int port, int slot, unsigned char *motor) { return 1; }

static void scenesFlags(int late)
{
    int i;
    for (i = 0; i < 9; i++) {
        int f = scenes[scene].flags[i];
        if (late ? f < 0 : f > 0) {
            gflagOn(late ? -f : f);
        }
    }
}

/* once a frame, where the game reads the controller, which the player may still use (start ends some scenes) */
static void scenesFrame(unsigned char *pad)
{
    static int quiet, stage;
    char s[120];
    int next = 0;

    stepFrames++;
    if (step == 3 && stage != stage_no) { /* on to another room */
        stepFrames = 0;
    }
    stage = stage_no;
    if (step == 0) {
        if (!kanbanBootEnd && stepFrames % 40 < 3) { /* the questions at the start: left and X in turn */
            pad[stepFrames % 80 < 40 ? 2 : 3] &= stepFrames % 80 < 40 ? ~0x80 : ~0x40;
        }
        next = kanbanBootEnd && stage_no == 1 && systemStatus[6] == 0 && stepFrames > 150;
    } else if (step == 1 && stage_no == scenes[scene].stage && systemStatus[6] == 0) {
        unsigned int obj = isysGObjSearchFromObjLayoutID(scenes[scene].object);
        if (!scenes[scene].object) { /* it begins by itself */
            step = 3, stepFrames = quiet = 0;
            put(s, sprintf(s, "BEGIN %d frame %d\n", scene + 1, lock_execIcoMisc));
        } else if (stepFrames > 60 && obj) {
            step = 2, stepFrames = 0;
            scenesFlags(1);
            if (scenes[scene].mail) {
                ACTSendMailCorrect(obj, scenes[scene].mail);
            }
        }
    } else if (step == 2) {
        if (current_layout_id == 55) {
            step = 3, stepFrames = quiet = 0;
            put(s, sprintf(s, "BEGIN %d frame %d\n", scene + 1, lock_execIcoMisc));
        } else if (HOW & (HAND | SWORD) && stepFrames & 8) {
            pad[3] &= ~(HOW & HAND ? 0x08 : 0x20);
        } else if (scenes[scene].mail && stepFrames % 300 == 0) { /* the room's script was perhaps still loading */
            ACTSendMailCorrect(isysGObjSearchFromObjLayoutID(scenes[scene].object), scenes[scene].mail);
        }
    }
    if (step == 3) { /* over: back to play for half a second, at the title, or something else for a long time */
        quiet = current_layout_id == 55 || systemStatus[6] ? 0 : quiet + 1;
        next = quiet >= (current_layout_id == 54 ? 15 : 300) || (stepFrames > 100 && stage_no == 1) || stepFrames > (stage_no < 47 ? 6000 : 18000);
        if (next) {
            put(s, sprintf(s, "END %d frame %d\n", scene + 1, lock_execIcoMisc - quiet));
        }
    } else if (step && stepFrames > 900) {
        next = 1;
        put(s, sprintf(s, "NONE %d: stage %d layout %d step %d\n", scene + 1, stage_no, current_layout_id, step));
    }
    if (next && systemStatus[6] == 0) {
        if (++scene >= SCENES_ALL) {
            end("\nDONE\n");
        }
        step = 1, stepFrames = 0;
        put(s, sprintf(s, "SCENE %d stage %d object %d\n", scene + 1, scenes[scene].stage, scenes[scene].object));
        gflagInit();
        soundDataSegAllClose(0, 2);
        seEnvForceClose = enable_game_pause = 1;
        kanbanInit(0);
        scpBoyControlReadDisable = 0;
        stgmgrForceSwitch(scenes[scene].stage);
        ACTGame_SetActors_Debug(scenes[scene].stage, 1);
        scenesFlags(0);
    }
}
