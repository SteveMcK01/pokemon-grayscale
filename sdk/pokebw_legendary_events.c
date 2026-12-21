/*
 * sdk/pokebw_legendary_events.c -- Native Gen 5 Legendary & Mythical Overworld
 * Encounters, Deliveryman Quest Clues, Trainer 526 Team Injection, and
 * Mailman Event Legality Stamping for Pokémon Grayscale.
 *
 * Events covered:
 *   - Deliveryman Quest Clues (objCode 0x46): intercepts Wonder Cards
 *     1002 (Keldeo), 1003 (Meloetta), and 1004 (Genesect) to deliver quest
 *     hints and activate each encounter while keeping Liberty Pass (1001)
 *     in its vanilla Deliveryman path.
 *   - Keldeo (#647, Lv. 15) in Moor of Icirrus (zone 346): awaits with
 *     Cobalion/Terrakion/Virizion in party, remains until caught, stamps SMR2012
 *     Mailman legality metadata (preserving caught ball), and immediately
 *     launches the native Secret Sword scene.
 *   - Meloetta (#648, Lv. 50) in Café Sonata (Castelia City): waits beside the
 *     guitarist, remains until caught, stamps SPR2013 Mailman metadata
 *     (preserving caught ball), and immediately launches the Relic Song scene.
 *   - Genesect (#649, Lv. 15) in P2 Laboratory (zone 239): appends Lv. 50
 *     Genesect to Plasma Scientist Dudley's (trainer 526) team; on victory he
 *     drops an interactable Poké Ball granting the official Plasma Genesect
 *     plus all 4 Drives (Douse, Shock, Burn, Chill).
 *   - Reshiram (#643, White) / Zekrom (#644, Black) (Lv. 50) on Dragonspiral
 *     Tower 7F Summit (zone 213) post-Elite Four with Gotta Catch 'Em All! ON:
 *     waits on pedestal (16, 12), remains until caught, stamps SPR2012 Mailman
 *     metadata (preserving caught ball).
 *
 * Linked into eidos_boot only (CMakeLists.txt).
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "pokebw_legendary_events.h"
#include "pokebw_events.h"
#include "pokebw_gear.h"
#include "pokebw_ow_sprites.h"
#include "pokebw_settings_ids.h"

#if defined(__GNUC__) || defined(__clang__)
#define POKEBW_LG_WEAK __attribute__((weak))
#else
#define POKEBW_LG_WEAK
#endif

#define LG_CARD_BYTES                0xCCu
#define LG_MAX_CARDS                 12u

#define LG_CARD_ID_KELDEO            1002u
#define LG_CARD_ID_MELOETTA          1003u
#define LG_CARD_ID_GENESECT          1004u

#define LG_FLAG_KELDEO_QUEST         1007u
#define LG_FLAG_KELDEO_CAUGHT        1008u
#define LG_FLAG_MELOETTA_QUEST       1009u
#define LG_FLAG_MELOETTA_CAUGHT      1010u
#define LG_FLAG_GENESECT_QUEST       1011u
#define LG_FLAG_GENESECT_BALL        1012u
#define LG_FLAG_GENESECT_CAUGHT      1013u
#define LG_FLAG_OPP_DRAGON_CAUGHT    1014u

#define LG_ZONE_DRAGONSPIRAL_SUMMIT  213u
#define LG_ZONE_P2_LAB_EXT           238u
#define LG_ZONE_P2_LAB               239u
#define LG_ZONE_MOOR_OF_ICIRRUS      346u

#define LG_SPECIES_RESHIRAM          643u
#define LG_SPECIES_ZEKROM            644u
#define LG_SPECIES_KELDEO            647u
#define LG_SPECIES_MELOETTA          648u
#define LG_SPECIES_GENESECT          649u
#define LG_SPECIES_COBALION          638u
#define LG_SPECIES_TERRAKION         639u
#define LG_SPECIES_VIRIZION          640u

#define LG_ITEM_DOUSE_DRIVE          116u
#define LG_ITEM_SHOCK_DRIVE          117u
#define LG_ITEM_BURN_DRIVE           118u
#define LG_ITEM_CHILL_DRIVE          119u

#define LG_TRAINER_DUDLEY            526u
#define LG_DELIVERY_OBJ_CODE         0x46u
#define LG_OBJ_ID_STATIC             0x00ECu /* Clear of wild (F6..FB) & follower (FD) */
#define LG_OBJ_ID_BALL               0x00EDu
#define LG_TILE_FX                   0x10000
#define LG_SE_DECIDE                 0x0547u
#define LG_BTL_RESULT_WIN            1u
#define LG_BTL_RESULT_CAPTURE        5u

#define LG_PARAM_SPECIES             0x05u
#define LG_PARAM_OT_ID               0x07u
#define LG_PARAM_IS_EGG              0x4Cu
#define LG_PARAM_FATEFUL             0x6Du
#define LG_PARAM_OT_NAME             0x8Eu
#define LG_PARAM_EGG_YEAR            0x8Fu
#define LG_PARAM_EGG_MONTH           0x90u
#define LG_PARAM_EGG_DAY             0x91u
#define LG_PARAM_EGG_LOC             0x95u
#define LG_PARAM_MET_LOC             0x96u
#define LG_PARAM_OT_GENDER           0x9Au
#define LG_PARAM_SPECIES_EXISTS      0xA9u
#define LG_PARAM_RIBBON_WISHING      0x8Cu /* POKE_TOOL_PARAM_RIBBON_CONTEST_EXTRA */

#define LG_BOX_MON_SIZE              0x88u
#define LG_BOX_MONS_PER_BOX          30u
#define LG_MAX_BOXES                 24u

#define LG_SCRIPT_ARC                0x39u
#define LG_EVENTDATA_ARC             0x7Du
#define LG_SCRIPT_WIDTH_NONE         0xFFu
#define LG_OP_END                    0x0002u
#define LG_OP_CALL                   0x0004u
#define LG_OP_RET                    0x0005u
#define LG_OP_CMD_END                0x001Du
#define LG_OP_JUMP                   0x001Eu
#define LG_OP_IF_JUMP                0x001Fu
#define LG_OP_IF_CALL                0x0020u
#define LG_OP_FIND_EVENT_MON         0x0220u /* 544: SCRCMD_EVENT_MON_CmdFindEventMonInParty */

#define LG_KIND_KELDEO               1
#define LG_KIND_MELOETTA             2
#define LG_KIND_DRAGON               3
#define LG_KIND_GENESECT_BALL        4

struct LgVecFx32 {
    int32_t x;
    int32_t y;
    int32_t z;
};

struct LgMmdlHeader {
    uint16_t objId;      /* 0x00 */
    uint16_t objCode;    /* 0x02 */
    uint16_t moveCode;   /* 0x04 */
    uint16_t eventType;  /* 0x06 */
    uint16_t eventFlag;  /* 0x08 */
    uint16_t eventId;    /* 0x0A */
    uint16_t dirHeader;  /* 0x0C */
    uint16_t param0;     /* 0x0E */
    uint16_t param1;     /* 0x10 */
    uint16_t param2;     /* 0x12 */
    int16_t  moveLimitX; /* 0x14 */
    int16_t  moveLimitZ; /* 0x16 */
    int32_t  posType;    /* 0x18 */
    uint16_t pos[4];     /* 0x1C */
};

struct LgMapHit {
    uint16_t kind;
    uint16_t index;
    uint16_t flags;
    uint16_t pad06;
    int32_t  attr;
    int32_t  height;
};

struct LgEncountParam {
    void    *gameData;
    void    *encountSave;
    int32_t  encountType;
    int32_t  triggerMode;
    uint32_t slotTableKind;
    uint8_t  slotCount;
    uint8_t  monCount;
    uint16_t leadSpecies;
    uint16_t leadItem;
    uint8_t  leadIsEgg;
    uint8_t  leadAbility;
    uint8_t  leadGender;
    uint8_t  leadNature;
    uint8_t  leadLevel;
    uint8_t  reserved1F;
    uint32_t ownerId;
    void    *myStatus;
    uint32_t flags;
};

struct LgEncountMon {
    uint16_t species;
    uint16_t heldItem;
    uint8_t  level;
    uint8_t  form;
    uint8_t  shinyMode;
    uint8_t  hiddenAbility;
    uint8_t  reserved08[8];
    uint8_t  forcedGender;
    uint8_t  reserved11[3];
};

struct LgMysteryData {
    uint8_t *buffer;
    uint32_t saveType;
    void    *extraSave;
};

struct LgRtcDate {
    uint32_t year;
    uint32_t month;
    uint32_t day;
    uint32_t week;
};

/* Compile-time layout assertions matching BW structs */
typedef char lg_hdr_chk[sizeof(struct LgMmdlHeader) == 0x24u ? 1 : -1];
typedef char lg_hit_chk[sizeof(struct LgMapHit) == 16u ? 1 : -1];
typedef char lg_mon_chk[sizeof(struct LgEncountMon) == 0x14u ? 1 : -1];

/* ARM9 symbols */
extern void    *GAMESYSTEM_GetGameData(const void *gameSystem) POKEBW_LG_WEAK;
extern void    *GAMESYSTEM_GetFieldMap(const void *gameSystem) POKEBW_LG_WEAK;
extern void    *GAMESYSTEM_GetGameComm(const void *gameSystem) POKEBW_LG_WEAK;
extern uint32_t GAME_COMM_GetKind(const void *comm) POKEBW_LG_WEAK;
extern void    *GAME_DATA_GetSaveControl(void *gameData) POKEBW_LG_WEAK;
extern void    *GAME_DATA_GetMyParty(const void *gd) POKEBW_LG_WEAK;
extern void    *GAME_DATA_GetMyItem(const void *gd) POKEBW_LG_WEAK;
extern void    *GAME_DATA_GetBoxManager(const void *gd) POKEBW_LG_WEAK;
extern void    *GAME_DATA_GetEventData(const void *gd) POKEBW_LG_WEAK;
extern uint8_t  GAME_DATA_IsSaving(const void *gd) POKEBW_LG_WEAK;
extern uint32_t GAME_DATA_GetLastBattleResult(const void *gd) POKEBW_LG_WEAK;
extern void    *ZUKAN_SAVE_GetFromGameData(void *gameData) POKEBW_LG_WEAK;
extern uint32_t ZUKAN_SAVE_IsNationalDexEnabled(void *zukan) POKEBW_LG_WEAK;
extern void     ZUKAN_SAVE_RegisterCaught(void *zukan, void *mon) POKEBW_LG_WEAK;

extern uint32_t POKEPARTY_GetCount(const void *party) POKEBW_LG_WEAK;
extern uint32_t POKEPARTY_GetBattleReadyCount(const void *party) POKEBW_LG_WEAK;
extern void    *POKEPARTY_GetMember(void *party, uint32_t pos) POKEBW_LG_WEAK;
extern uint32_t POKEPARTY_Add(void *party, const void *member) POKEBW_LG_WEAK;

extern uint8_t  BOX_SAVEDATA_GetUsableBoxCount(void *boxMgr) POKEBW_LG_WEAK;
extern int      BOX_SAVEDATA_CountPokemonInBox(void *boxMgr, uint32_t box) POKEBW_LG_WEAK;
extern void    *BOX_SAVEDATA_GetBoxPokemon(void *boxMgr, uint32_t box) POKEBW_LG_WEAK;
extern int      BOX_SAVEDATA_AddPokemon(void *boxMgr, const void *boxMon) POKEBW_LG_WEAK;

extern void    *POKE_TOOL_Create(uint16_t species, uint16_t level, uint64_t otId, uint16_t heapId) POKEBW_LG_WEAK;
extern uint32_t POKE_TOOL_GetPartyValue(void *pp, uint32_t paramId, uintptr_t arg) POKEBW_LG_WEAK;
extern void     POKE_TOOL_SetPartyValue(void *pp, uint32_t paramId, uintptr_t value) POKEBW_LG_WEAK;
extern uint32_t POKE_TOOL_GetBoxValue(void *ppp, uint32_t paramId, uintptr_t arg) POKEBW_LG_WEAK;
extern void     POKE_TOOL_SetBoxValue(void *box, uint32_t paramId, uintptr_t value) POKEBW_LG_WEAK;
extern void    *POKE_TOOL_CastToBoxParam(void *mon) POKEBW_LG_WEAK;
extern void     POKE_TOOL_RecalcParam(void *pp) POKEBW_LG_WEAK;
extern void     POKE_TOOL_SetMoveSlot(void *pp, uint16_t move, uint32_t slot) POKEBW_LG_WEAK;
extern void     POKE_TOOL_RecoverAllPP(void *pp) POKEBW_LG_WEAK;
extern void     POKE_TOOL_SetBoxMoveSlot(void *box, uint16_t move, uint32_t slot) POKEBW_LG_WEAK;
extern void     POKE_TOOL_RecoverBoxAllPP(void *box) POKEBW_LG_WEAK;
extern void     SAVE_EVENT_WriteWithDate(void *boxParam, uint32_t eventId, uint32_t year, uint32_t month, uint32_t day) POKEBW_LG_WEAK;

extern uint32_t MYITEM_SAVEDATA_GetItemQuantity(void *bag, uint16_t itemId, uint16_t heapId) POKEBW_LG_WEAK;
extern uint32_t MYITEM_SAVEDATA_CanAddItem(void *bag, uint16_t itemId, uint16_t quantity, uint16_t heapId) POKEBW_LG_WEAK;
extern uint32_t MYITEM_SAVEDATA_AddItem(void *bag, uint16_t itemId, uint16_t quantity, uint16_t heapId) POKEBW_LG_WEAK;

extern void     MYSTERY_DATA_Load(struct LgMysteryData *data, void *save, int mode, int heapId) POKEBW_LG_WEAK;
extern uint32_t MYSTERY_DATA_GetCardMax(struct LgMysteryData *data) POKEBW_LG_WEAK;
extern uint32_t MYSTERY_DATA_IsCardExist(struct LgMysteryData *data, uint32_t slot) POKEBW_LG_WEAK;
extern int      MYSTERY_DATA_IsCardReceived(struct LgMysteryData *data, uint32_t slot) POKEBW_LG_WEAK;
extern int      MYSTERY_DATA_GetCard(struct LgMysteryData *data, uint32_t slot, void *out) POKEBW_LG_WEAK;
extern void     MYSTERY_DATA_SetCardReceived(struct LgMysteryData *data, uint32_t slot) POKEBW_LG_WEAK;
extern int      MYSTERY_DATA_IsEventFlag(struct LgMysteryData *data, uint32_t flag) POKEBW_LG_WEAK;
extern void     MYSTERY_DATA_SetEventFlag(struct LgMysteryData *data, uint32_t flag) POKEBW_LG_WEAK;

extern uint32_t ZONEDATA_IsNormalFieldZone(uint32_t id) POKEBW_LG_WEAK;
extern uint32_t ZONEDATA_IsUnionRoom(uint32_t id) POKEBW_LG_WEAK;
extern uint32_t ZONEDATA_GetPlaceNameId(uint32_t id) POKEBW_LG_WEAK;
extern uint32_t ZONEDATA_GetEventDataId(uint32_t id) POKEBW_LG_WEAK;
extern uint32_t ARC_TOOL_GetMemberSize(uint32_t archiveID, uint32_t memberIdx) POKEBW_LG_WEAK;
extern void    *ARC_TOOL_LoadMember(uint32_t archiveID, uint32_t memberIdx, uint16_t heapID) POKEBW_LG_WEAK;
extern uint32_t GFL_HEAP_Free(void *ptr) POKEBW_LG_WEAK;

extern void    *GAME_EVENT_Create(void *gameSystem, void *parent,
                                   int (*func)(void *event, int *seq, void *work),
                                   uint32_t workSize) POKEBW_LG_WEAK;
extern void    *GAME_EVENT_GetWork(void *event) POKEBW_LG_WEAK;
extern void     GAME_EVENT_CallEvent(void *parent, void *child) POKEBW_LG_WEAK;
extern void    *BTL_SETUP_Create(uint32_t heap) POKEBW_LG_WEAK;
extern void    *BTL_SETUP_GetParty(void *param, int client) POKEBW_LG_WEAK;
extern void    *STRBUF_Create(uint32_t capacity, uint32_t heapId) POKEBW_LG_WEAK;
extern void     STRBUF_Delete(void *strbuf) POKEBW_LG_WEAK;
extern void     STRBUF_Clear(void *strbuf) POKEBW_LG_WEAK;
extern void     STRBUF_AppendChar(void *strbuf, uint16_t ch) POKEBW_LG_WEAK;
extern uint32_t KEY_GetTrg(void) POKEBW_LG_WEAK;
extern int      TOUCHPANEL_GetTrg(void) POKEBW_LG_WEAK;
extern uint32_t WIPE_SYS_EndCheck(void) POKEBW_LG_WEAK;
extern void     GFL_USE_PlaySeDefaultVolume(unsigned int se) POKEBW_LG_WEAK;
extern uint32_t PM_VOICE_Play(uint32_t species, uint32_t form, uint32_t pan, uint32_t dual,
                              uint32_t volumeBiasB, uint32_t frequencyOffsetB,
                              uint32_t reverse, void **recordedVoice) POKEBW_LG_WEAK;
extern void     GF_STANDARD_GetCachedDate(struct LgRtcDate *date) POKEBW_LG_WEAK;
extern uint32_t bw_mod_script_operand_width(uint32_t vm, uint32_t opcode) POKEBW_LG_WEAK;

/* ov010 symbols */
extern void    *ov010_MYSTERY_GIFT_CreateMon(const void *gift, int heapId, void *gameData) POKEBW_LG_WEAK;
extern void    *ov010_EVENTDATA_SYSTEM_GetNpcHeaders(void *sys) POKEBW_LG_WEAK;
extern uint16_t ov010_EVENTDATA_SYSTEM_GetNpcCount(void *sys) POKEBW_LG_WEAK;
extern uint16_t ov010_SCRIPT_SYS_GetScriptFileId(
    uint32_t zoneId, uint32_t scriptId,
    uint16_t *outFileId, uint16_t *outTextBank, uint16_t *outTextMsgId) POKEBW_LG_WEAK;
extern void    *ov010_EVENT_BATTLE_CreateScriptedBattle(
    void *gameSystem, void *battleSrc, void *btlSetup, int returnImmediately, int effectId) POKEBW_LG_WEAK;
extern void    *ov010_FLDMMDL_AddMmdl(void *sys, const struct LgMmdlHeader *header, int zoneId) POKEBW_LG_WEAK;
extern void     ov010_FLDMMDL_DeleteMmdl(void *mmdl) POKEBW_LG_WEAK;
extern void    *ov010_FLDMMDL_SysGetFreeMmdl(void *sys) POKEBW_LG_WEAK;
extern void    *ov010_FLDMMDL_SysSearchObjId(void *sys, uint32_t objId) POKEBW_LG_WEAK;
extern void    *ov010_FLDMMDL_SysGetFieldMap(void *sys) POKEBW_LG_WEAK;
extern int      ov010_FLDMMDL_SysCheckDrawInit(void *sys) POKEBW_LG_WEAK;
extern int      ov010_FLDMMDL_SysIsDrawEnable(void *sys) POKEBW_LG_WEAK;
extern int      ov010_FLDMMDL_SysSearchUseMmdl(const void *sys, void **out, uint32_t *iter) POKEBW_LG_WEAK;
extern void     ov010_FLDMMDL_SysPauseMove(void *mmdlSys) POKEBW_LG_WEAK;
extern void     ov010_FLDMMDL_SysResumeMove(void *mmdlSys) POKEBW_LG_WEAK;
extern uint16_t ov010_FLDMMDL_GetObjCode(void *mmdl) POKEBW_LG_WEAK;
extern uint16_t ov010_FLDMMDL_GetDirDisp(void *mmdl) POKEBW_LG_WEAK;
extern void     ov010_FLDMMDL_SetDirDispCheckPause(void *mmdl, int dir) POKEBW_LG_WEAK;
extern void     ov010_FLDMMDL_SetDirAll(void *mmdl, uint16_t dir) POKEBW_LG_WEAK;
extern void     ov010_FLDMMDL_GetPos(const void *mmdl, struct LgVecFx32 *out) POKEBW_LG_WEAK;
extern void     ov010_FLDMMDL_SetStatusBitVanish(void *mmdl, int flag) POKEBW_LG_WEAK;
extern void     ov010_FLDMMDL_SetStatusBitFellowHit(void *mmdl, int flag) POKEBW_LG_WEAK;
extern void     ov010_FLDMMDL_SetStatusBitHeightGetOff(void *mmdl, int flag) POKEBW_LG_WEAK;
extern void     ov010_FLDMMDL_SetStatusBitAttrGetOff(void *mmdl, int flag) POKEBW_LG_WEAK;
extern void     ov010_FLDMMDL_SetStatusBitZoneDeleteOff(void *mmdl, int flag) POKEBW_LG_WEAK;
extern void     ov010_FLDMMDL_SetMoveBitAttrEffectOff(void *mmdl, int flag) POKEBW_LG_WEAK;

/* ov021 symbols */
extern void    *ov021_FIELDMAP_GetGameSystem(void *fieldMap) POKEBW_LG_WEAK;
extern uint16_t ov021_FIELDMAP_GetZoneId(void *fieldMap) POKEBW_LG_WEAK;
extern void    *ov021_FIELDMAP_GetFieldPlayer(void *fieldMap) POKEBW_LG_WEAK;
extern int      ov021_FIELDMAP_IsFieldPlayerCreated(void *fieldMap) POKEBW_LG_WEAK;
extern void    *ov021_FIELDMAP_GetMmdlSys(void *fieldMap) POKEBW_LG_WEAK;
extern void    *ov021_FIELDMAP_GetMsgBg(void *fieldMap) POKEBW_LG_WEAK;
extern uint16_t ov021_FIELDMAP_GetHeapId(void *fieldMap) POKEBW_LG_WEAK;
extern void    *ov021_FIELDMAP_GetG3dMapper(void *fieldMap) POKEBW_LG_WEAK;
extern void    *ov021_FIELDMAP_GetEncount(void *fieldMap) POKEBW_LG_WEAK;
extern void    *ov021_FIELDMAP_GetWeather(void *fieldMap) POKEBW_LG_WEAK;
extern void    *ov021_FIELDMAP_GetPlaceName(void *fieldMap) POKEBW_LG_WEAK;
extern void    *ov021_FIELDMAP_GetSubscreen(void *fieldMap) POKEBW_LG_WEAK;
extern int      ov021_FIELDMAP_IsEventActive(void *fieldMap) POKEBW_LG_WEAK;
extern int      ov021_FIELDMAP_IsMmdlDrawEnabled(int zoneId) POKEBW_LG_WEAK;
extern void     ov021_FIELD_PLAYER_GetPos(void *player, struct LgVecFx32 *out) POKEBW_LG_WEAK;
extern uint16_t ov021_FIELD_PLAYER_GetDirDisp(void *player) POKEBW_LG_WEAK;
extern int      ov021_FIELD_PLAYER_GetFormSlot(void *player) POKEBW_LG_WEAK;
extern void     ov021_FIELD_PLAYER_ResetGridHold(void *player, int a) POKEBW_LG_WEAK;
extern void     ov021_FIELD_PLAYER_StopGridForcedMove(void *player) POKEBW_LG_WEAK;
extern void    *ov021_FIELD_PLAYER_GetMmdl(void *player) POKEBW_LG_WEAK;
extern uint32_t ov021_FIELD_SUBSCREEN_GetMode(void *subscreen) POKEBW_LG_WEAK;
extern void    *ov021_FIELD_PLACE_NAME_Cancel(void *placeName) POKEBW_LG_WEAK;
extern void     ov021_FIELD_EVENT_CHECK_StopSoundAfterEvent(void *gameSystem, void *fieldMap) POKEBW_LG_WEAK;
extern int      ov021_FIELD_G3D_MAPPER_QueryNearestHit(
    void *mapper, const struct LgVecFx32 *pos, struct LgMapHit *outHit) POKEBW_LG_WEAK;
extern int      ov021_MAP_ATTR_IsPresent(uint32_t attr) POKEBW_LG_WEAK;
extern uint16_t ov021_MAP_ATTR_GetFlags(uint32_t attr) POKEBW_LG_WEAK;
extern uint16_t ov021_WEATHER_GetWeatherId(void *weather) POKEBW_LG_WEAK;
extern void     ov021_FIELD_ENCOUNT_SetupParam(
    void *param, void *gameData, int encountType, int triggerMode, uint16_t weather) POKEBW_LG_WEAK;
extern void     ov021_FIELD_ENCOUNT_SetupWildBattle(
    void *encount, void *param, void *btlSetup, uint16_t heapId, void *mons) POKEBW_LG_WEAK;
extern void    *ov021_PDW_POSTMAN_FindMysteryCard(void *data, int *outSlot, void *card) POKEBW_LG_WEAK;
extern void    *ov021_FIELD_MSGBG_CreateBottomSysWin(void *msgBg, void *msgData) POKEBW_LG_WEAK;
extern int      ov021_FIELD_MSGBG_DeleteSysWin(void *sysWin) POKEBW_LG_WEAK;
extern void     ov021_FIELD_MSGBG_ClearSysWin(void *sysWin) POKEBW_LG_WEAK;
extern void     ov021_FIELD_MSGBG_SysWinPrintStr(void *sysWin, uint32_t x, uint16_t y, void *str) POKEBW_LG_WEAK;
extern uint32_t ov021_FIELD_MSGBG_SysWinMain(void *sysWin) POKEBW_LG_WEAK;
extern void     ov021_FIELD_MSGBG_SysWinDrawCursor(void *sysWin) POKEBW_LG_WEAK;

/* Linker __real_ targets (CMakeLists.txt) */
extern void *__real_ov010_SCRIPT_SYS_CreateScriptEventSimple(
    void *fieldSys, uint16_t scriptId, void *target, int reserved);
extern void __real_ov021_FIELD_ENCOUNT_SetupTrainerBattle(
    void *encount, void *btlSetup, uint32_t rule, uint32_t partnerId,
    uint32_t trainerId1, uint32_t trainerId2, uint16_t heapId);

/* ------------------------------------------------------------------ */
/* Module state                                                       */
/* ------------------------------------------------------------------ */

static void    *g_lg_sys = NULL;
static void    *g_lg_mmdl = NULL;
static uint16_t g_lg_zone = 0xFFFFu;
static uint16_t g_lg_obj_id = 0u;
static uint16_t g_lg_obj_code = 0u;
static uint16_t g_lg_species = 0u;
static uint8_t  g_lg_kind = 0u;
static int16_t  g_lg_gx = 0;
static int16_t  g_lg_gz = 0;
static struct LgVecFx32 g_lg_pos = { 0, 0, 0 };

static int      g_dudley_battle_active = 0;
static uint16_t g_cached_ball_objcode = 0u;

static uint16_t g_scanned_zone = 0xFFFFu;
static uint16_t g_keldeo_script_id = 0u;
static uint16_t g_meloetta_script_id = 0u;
static uint8_t  g_pending_repair_script = 0u;

static void discover_zone_event_scripts(void *gd, uint16_t zoneId);
static const struct LgMmdlHeader *find_npc_header_by_script(void *gd, uint16_t scriptId);
static void repair_existing_caught_legendaries(void *gd, void *mmdlSys, uint16_t zone_id);

static uint16_t rd16_le(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void lg_strbuf_set_ascii(void *strbuf, const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    if (strbuf == NULL || STRBUF_Clear == NULL || STRBUF_AppendChar == NULL) {
        return;
    }
    STRBUF_Clear(strbuf);
    if (p == NULL) {
        return;
    }
    while (*p != '\0') {
        STRBUF_AppendChar(strbuf, (*p == '\n') ? 0xFFFEu : (uint16_t)(*p));
        p++;
    }
}

static void ascii_to_utf16(uint16_t dst[8], const char *ascii)
{
    size_t i = 0u;
    while (i < 7u && ascii[i] != '\0') {
        dst[i] = (uint16_t)(uint8_t)ascii[i];
        i++;
    }
    dst[i] = 0xFFFFu;
}

static void today_nds_date(uint32_t *out_year, uint32_t *out_month, uint32_t *out_day)
{
    struct LgRtcDate d;
    if (GF_STANDARD_GetCachedDate != NULL) {
        memset(&d, 0, sizeof(d));
        GF_STANDARD_GetCachedDate(&d);
        if (d.month >= 1u && d.month <= 12u && d.day >= 1u && d.day <= 31u) {
            *out_year = (d.year >= 2000u) ? (d.year - 2000u) : (d.year & 0xFFu);
            *out_month = d.month;
            *out_day = d.day;
            return;
        }
    }
    *out_year = 26u;
    *out_month = 12u;
    *out_day = 21u;
}

/* ------------------------------------------------------------------ */
/* Mystery Data & Quest State Helpers                                 */
/* ------------------------------------------------------------------ */

static int open_mystery_data(void *gd, struct LgMysteryData *md)
{
    void *save;
    if (gd == NULL || GAME_DATA_GetSaveControl == NULL || MYSTERY_DATA_Load == NULL || md == NULL) {
        return 0;
    }
    save = GAME_DATA_GetSaveControl(gd);
    if (save == NULL) {
        return 0;
    }
    memset(md, 0, sizeof(*md));
    MYSTERY_DATA_Load(md, save, 0, 0);
    return (md->buffer != NULL) ? 1 : 0;
}

static int lg_flag_is_set(void *gd, uint32_t flag_id)
{
    struct LgMysteryData md;
    if (MYSTERY_DATA_IsEventFlag == NULL || !open_mystery_data(gd, &md)) {
        return 0;
    }
    return MYSTERY_DATA_IsEventFlag(&md, flag_id) != 0 ? 1 : 0;
}

static void lg_flag_set(void *gd, uint32_t flag_id)
{
    struct LgMysteryData md;
    if (MYSTERY_DATA_SetEventFlag == NULL || !open_mystery_data(gd, &md)) {
        return;
    }
    MYSTERY_DATA_SetEventFlag(&md, flag_id);
    pokebw_gear_mark_dirty();
}

static int card_waiting_at_postman(struct LgMysteryData *md, uint16_t card_id)
{
    uint32_t max_cards, i;
    uint8_t card[LG_CARD_BYTES];

    if (md == NULL || MYSTERY_DATA_IsCardExist == NULL ||
        MYSTERY_DATA_IsCardReceived == NULL || MYSTERY_DATA_GetCard == NULL) {
        return 0;
    }
    max_cards = (MYSTERY_DATA_GetCardMax != NULL) ? MYSTERY_DATA_GetCardMax(md) : LG_MAX_CARDS;
    if (max_cards > LG_MAX_CARDS) {
        max_cards = LG_MAX_CARDS;
    }
    for (i = 0u; i < max_cards; i++) {
        if (MYSTERY_DATA_IsCardExist(md, i) == 0u ||
            MYSTERY_DATA_IsCardReceived(md, i) != 0) {
            continue;
        }
        memset(card, 0, sizeof(card));
        if (MYSTERY_DATA_GetCard(md, i, card) != 0 && rd16_le(card + 0xB0u) == card_id) {
            return 1;
        }
    }
    return 0;
}

static int lg_quest_active(
    void *gd, uint16_t card_id, uint32_t quest_flag, uint32_t caught_flag)
{
    struct LgMysteryData md;

    if (MYSTERY_DATA_IsEventFlag == NULL || !open_mystery_data(gd, &md)) {
        return 0;
    }
    if (MYSTERY_DATA_IsEventFlag(&md, caught_flag) != 0) {
        return 0;
    }
    if (MYSTERY_DATA_IsEventFlag(&md, quest_flag) != 0) {
        return 1;
    }
    /* Compatibility for saves that already claimed this Wonder Card before updating */
    if (MYSTERY_DATA_IsEventFlag(&md, card_id) != 0 &&
        !card_waiting_at_postman(&md, card_id)) {
        return 1;
    }
    return 0;
}

static int compute_postgame(void *gd)
{
    void *zukan;
    if (gd == NULL || ZUKAN_SAVE_GetFromGameData == NULL ||
        ZUKAN_SAVE_IsNationalDexEnabled == NULL) {
        return 0;
    }
    zukan = ZUKAN_SAVE_GetFromGameData(gd);
    return (zukan != NULL && ZUKAN_SAVE_IsNationalDexEnabled(zukan) != 0u) ? 1 : 0;
}

static int party_has_swords_trio(void *gd)
{
    void *party;
    uint32_t cnt, i;
    int has_cob = 0, has_ter = 0, has_vir = 0;

    if (gd == NULL || GAME_DATA_GetMyParty == NULL || POKEPARTY_GetCount == NULL ||
        POKEPARTY_GetMember == NULL || POKE_TOOL_GetPartyValue == NULL) {
        return 0;
    }
    party = GAME_DATA_GetMyParty(gd);
    if (party == NULL) {
        return 0;
    }
    cnt = POKEPARTY_GetCount(party);
    if (cnt > 6u) {
        cnt = 6u;
    }
    for (i = 0u; i < cnt; i++) {
        void *mon = POKEPARTY_GetMember(party, i);
        uint32_t sp;
        if (mon == NULL || POKE_TOOL_GetPartyValue(mon, LG_PARAM_IS_EGG, 0u) != 0u) {
            continue;
        }
        sp = POKE_TOOL_GetPartyValue(mon, LG_PARAM_SPECIES, 0u);
        if (sp == LG_SPECIES_COBALION) has_cob = 1;
        else if (sp == LG_SPECIES_TERRAKION) has_ter = 1;
        else if (sp == LG_SPECIES_VIRIZION) has_vir = 1;
    }
    return (has_cob && has_ter && has_vir) ? 1 : 0;
}

uint32_t pokebw_legendary_get_status_bits(void *gameData)
{
    uint32_t mask = 0u;
    struct LgMysteryData md;

    if (MYSTERY_DATA_IsEventFlag == NULL || !open_mystery_data(gameData, &md)) {
        return 0u;
    }
    if (MYSTERY_DATA_IsEventFlag(&md, LG_FLAG_KELDEO_CAUGHT) != 0) {
        mask |= POKEBW_EVT_ST_KELDEO_CAUGHT;
    } else if (MYSTERY_DATA_IsEventFlag(&md, LG_FLAG_KELDEO_QUEST) != 0 ||
               (MYSTERY_DATA_IsEventFlag(&md, LG_CARD_ID_KELDEO) != 0 &&
                !card_waiting_at_postman(&md, LG_CARD_ID_KELDEO))) {
        mask |= POKEBW_EVT_ST_KELDEO_ACTIVE;
    }
    if (MYSTERY_DATA_IsEventFlag(&md, LG_FLAG_MELOETTA_CAUGHT) != 0) {
        mask |= POKEBW_EVT_ST_MELOETTA_CAUGHT;
    } else if (MYSTERY_DATA_IsEventFlag(&md, LG_FLAG_MELOETTA_QUEST) != 0 ||
               (MYSTERY_DATA_IsEventFlag(&md, LG_CARD_ID_MELOETTA) != 0 &&
                !card_waiting_at_postman(&md, LG_CARD_ID_MELOETTA))) {
        mask |= POKEBW_EVT_ST_MELOETTA_ACTIVE;
    }
    if (MYSTERY_DATA_IsEventFlag(&md, LG_FLAG_GENESECT_CAUGHT) != 0) {
        mask |= POKEBW_EVT_ST_GENESECT_CAUGHT;
    } else if (MYSTERY_DATA_IsEventFlag(&md, LG_FLAG_GENESECT_QUEST) != 0 ||
               MYSTERY_DATA_IsEventFlag(&md, LG_FLAG_GENESECT_BALL) != 0 ||
               (MYSTERY_DATA_IsEventFlag(&md, LG_CARD_ID_GENESECT) != 0 &&
                !card_waiting_at_postman(&md, LG_CARD_ID_GENESECT))) {
        mask |= POKEBW_EVT_ST_GENESECT_ACTIVE;
    }
    if (MYSTERY_DATA_IsEventFlag(&md, LG_FLAG_OPP_DRAGON_CAUGHT) != 0) {
        mask |= POKEBW_EVT_ST_OPP_DRAGON_CAUGHT;
    }
    return mask;
}

int pokebw_legendary_should_trigger_genesect_scientist(void *gameData)
{
    if (gameData == NULL) {
        return 0;
    }
    if (lg_flag_is_set(gameData, LG_FLAG_GENESECT_BALL) ||
        lg_flag_is_set(gameData, LG_FLAG_GENESECT_CAUGHT)) {
        return 0;
    }
    return lg_quest_active(
        gameData, LG_CARD_ID_GENESECT, LG_FLAG_GENESECT_QUEST, LG_FLAG_GENESECT_CAUGHT);
}

/* ------------------------------------------------------------------ */
/* Script CFG Scanner (Moor of Icirrus Keldeo & Café Sonata Meloetta) */
/* ------------------------------------------------------------------ */

static uint32_t lg_script_op_width(uint16_t op)
{
    if (bw_mod_script_operand_width != NULL) {
        return bw_mod_script_operand_width(0u, (uint32_t)op);
    }
    switch (op) {
    case 0x0000u: case 0x0001u: case 0x0002u: case 0x0005u:
    case 0x001Du:
        return 0u;
    case 0x0004u: case 0x001Eu:
        return 4u;
    case 0x001Fu: case 0x0020u:
        return 5u;
    case 0x0220u:
        return 8u;
    default:
        return LG_SCRIPT_WIDTH_NONE;
    }
}

static uint32_t lg_next_entry_boundary(const uint8_t *buf, uint32_t sz, uint32_t after_off)
{
    uint32_t best = sz;
    uint32_t p;

    for (p = 0u; p + 4u <= sz && p < 512u; p += 4u) {
        uint16_t tag = rd16_le(buf + p);
        uint32_t rel, start;
        if (tag == 0xFD13u) {
            break;
        }
        rel = rd32_le(buf + p);
        if (rel >= sz) {
            break;
        }
        start = p + 4u + rel;
        if (start > after_off && start < best) {
            best = start;
        }
    }
    return best;
}

static int lg_addr_in_list(uint32_t addr, const uint32_t *arr, int count)
{
    int i;
    for (i = 0; i < count; i++) {
        if (arr[i] == addr) {
            return 1;
        }
    }
    return 0;
}

static void lg_push_block(
    int64_t targetOff, uint32_t sz,
    uint32_t queue[32], int *qtail,
    const uint32_t visited[48], int vcount)
{
    uint32_t addr;
    if (targetOff < 0 || (uint64_t)targetOff + 2u > (uint64_t)sz || *qtail >= 32) {
        return;
    }
    addr = (uint32_t)targetOff;
    if (lg_addr_in_list(addr, visited, vcount) || lg_addr_in_list(addr, queue, *qtail)) {
        return;
    }
    queue[(*qtail)++] = addr;
}

static void lg_scan_bytes_for_event_mon(
    const uint8_t *buf, uint32_t sz, uint32_t start, uint32_t max_bytes,
    int *out_keldeo, int *out_meloetta)
{
    uint32_t off, end;

    if (buf == NULL || start >= sz) {
        return;
    }
    end = start + max_bytes;
    if (end > sz || end < start) {
        end = sz;
    }
    for (off = start; off + 10u <= end; off += 1u) {
        if (rd16_le(buf + off) == LG_OP_FIND_EVENT_MON) {
            uint16_t sp = rd16_le(buf + off + 2u);
            uint16_t sig = rd16_le(buf + off + 4u);
            if (sig <= 1u) {
                if (sp == LG_SPECIES_KELDEO) *out_keldeo = 1;
                else if (sp == LG_SPECIES_MELOETTA) *out_meloetta = 1;
            }
        }
    }
}

static void lg_walk_entry_for_event_mon(
    const uint8_t *buf, uint32_t sz, uint32_t entryStart,
    int *out_keldeo, int *out_meloetta)
{
    uint32_t queue[32], visited[48];
    int qhead = 0, qtail = 0, vcount = 0, insns = 0;

    if (entryStart + 2u > sz) {
        return;
    }
    queue[qtail++] = entryStart;
    while (qhead < qtail && vcount < 48 && insns < 400) {
        uint32_t pc = queue[qhead++];
        int steps;

        if (lg_addr_in_list(pc, visited, vcount)) {
            continue;
        }
        visited[vcount++] = pc;

        for (steps = 0; steps < 200 && pc + 2u <= sz && insns < 400; steps++) {
            uint16_t op;
            uint32_t w;

            if (steps > 0 && lg_addr_in_list(pc, visited, vcount)) {
                break;
            }
            op = rd16_le(buf + pc);
            insns++;
            w = lg_script_op_width(op);
            if (w == LG_SCRIPT_WIDTH_NONE || pc + 2u + w > sz) {
                uint32_t bound = lg_next_entry_boundary(buf, sz, pc);
                uint32_t span = (bound > pc) ? (bound - pc) : 0u;
                if (span > 256u) span = 256u;
                lg_scan_bytes_for_event_mon(buf, sz, pc, span, out_keldeo, out_meloetta);
                break;
            }
            if (op == LG_OP_FIND_EVENT_MON && w == 8u) {
                uint16_t sp = rd16_le(buf + pc + 2u);
                if (sp == LG_SPECIES_KELDEO) *out_keldeo = 1;
                else if (sp == LG_SPECIES_MELOETTA) *out_meloetta = 1;
            } else if (op == LG_OP_CALL && w == 4u) {
                int32_t jmpRel = (int32_t)rd32_le(buf + pc + 2u);
                lg_push_block((int64_t)pc + 6 + (int64_t)jmpRel, sz, queue, &qtail, visited, vcount);
            } else if (op == LG_OP_JUMP && w == 4u) {
                int32_t jmpRel = (int32_t)rd32_le(buf + pc + 2u);
                lg_push_block((int64_t)pc + 6 + (int64_t)jmpRel, sz, queue, &qtail, visited, vcount);
                break;
            } else if ((op == LG_OP_IF_JUMP || op == LG_OP_IF_CALL) && w == 5u) {
                int32_t jmpRel = (int32_t)rd32_le(buf + pc + 3u);
                lg_push_block((int64_t)pc + 7 + (int64_t)jmpRel, sz, queue, &qtail, visited, vcount);
            } else if (op == LG_OP_END || op == LG_OP_RET || op == LG_OP_CMD_END) {
                break;
            }
            pc += 2u + w;
        }
    }
}

static void discover_zone_event_scripts(void *gd, uint16_t zoneId)
{
    uint16_t fileId = 0u, txtBank = 0u, txtMsg = 0u;
    uint32_t sz, p, entryCount = 0u, i;
    uint8_t *buf;

    if (g_scanned_zone == zoneId) {
        return;
    }
    g_scanned_zone = zoneId;
    g_keldeo_script_id = 0u;
    g_meloetta_script_id = 0u;

    if (ov010_SCRIPT_SYS_GetScriptFileId == NULL || ARC_TOOL_GetMemberSize == NULL ||
        ARC_TOOL_LoadMember == NULL || GFL_HEAP_Free == NULL) {
        return;
    }
    ov010_SCRIPT_SYS_GetScriptFileId((uint32_t)zoneId, 1u, &fileId, &txtBank, &txtMsg);
    (void)txtBank;
    (void)txtMsg;

    sz = ARC_TOOL_GetMemberSize(LG_SCRIPT_ARC, (uint32_t)fileId);
    if (sz < 8u || sz > 262144u) {
        return;
    }
    buf = (uint8_t *)ARC_TOOL_LoadMember(LG_SCRIPT_ARC, (uint32_t)fileId, 4u);
    if (buf == NULL) {
        return;
    }

    for (p = 0u; p + 2u <= sz && p < 512u; p += 4u) {
        if (rd16_le(buf + p) == 0xFD13u) {
            entryCount = p / 4u;
            break;
        }
    }

    for (i = 0u; i < entryCount; i++) {
        uint32_t rel = rd32_le(buf + i * 4u);
        uint32_t start = i * 4u + 4u + rel;
        uint16_t cand = (uint16_t)(i + 1u);
        int has_k = 0, has_m = 0;

        if (rel >= sz || start + 2u > sz) {
            continue;
        }
        lg_walk_entry_for_event_mon(buf, sz, start, &has_k, &has_m);
        if (has_k &&
            (g_keldeo_script_id == 0u ||
             (find_npc_header_by_script(gd, g_keldeo_script_id) == NULL &&
              find_npc_header_by_script(gd, cand) != NULL))) {
            g_keldeo_script_id = cand;
        }
        if (has_m &&
            (g_meloetta_script_id == 0u ||
             (find_npc_header_by_script(gd, g_meloetta_script_id) == NULL &&
              find_npc_header_by_script(gd, cand) != NULL))) {
            g_meloetta_script_id = cand;
        }
    }

    (void)GFL_HEAP_Free(buf);
    if (g_keldeo_script_id != 0u || g_meloetta_script_id != 0u) {
        fprintf(stderr, "eidos: legendary: zone=%u file=%u keldeoScript=%u meloettaScript=%u\n",
                (unsigned)zoneId, (unsigned)fileId,
                (unsigned)g_keldeo_script_id, (unsigned)g_meloetta_script_id);
    }
}

/* ------------------------------------------------------------------ */
/* Item Ball objCode & Tile Helpers                                   */
/* ------------------------------------------------------------------ */

static uint16_t find_pokeball_objcode_in_zone_arc(uint32_t zone_id)
{
    uint32_t ev_id, sz, bg_cnt, npc_cnt, off, i;
    uint8_t *buf;
    uint16_t found = 0u;

    if (ZONEDATA_GetEventDataId == NULL || ARC_TOOL_GetMemberSize == NULL ||
        ARC_TOOL_LoadMember == NULL || GFL_HEAP_Free == NULL) {
        return 0u;
    }
    ev_id = ZONEDATA_GetEventDataId(zone_id);
    sz = ARC_TOOL_GetMemberSize(LG_EVENTDATA_ARC, ev_id);
    if (sz < 8u || sz > 65536u) {
        return 0u;
    }
    buf = (uint8_t *)ARC_TOOL_LoadMember(LG_EVENTDATA_ARC, ev_id, 4u);
    if (buf == NULL) {
        return 0u;
    }
    /* First 4 bytes are EventData fileSize, followed by EventFileData.counts[4] at +4 */
    bg_cnt = (uint32_t)buf[4];
    npc_cnt = (uint32_t)buf[5];
    off = 8u + bg_cnt * 0x14u;
    for (i = 0u; i < npc_cnt && off + 0x24u <= sz; i++, off += 0x24u) {
        uint16_t script_id = rd16_le(buf + off + 0x0Au);
        if (script_id >= 7000u && script_id <= 7999u) {
            uint16_t oc = rd16_le(buf + off + 0x02u);
            if (oc != 0u) {
                found = oc;
                break;
            }
        }
    }
    (void)GFL_HEAP_Free(buf);
    return found;
}

static uint16_t resolve_pokeball_objcode(void *gd)
{
    static const uint16_t k_probe_zones[] = {
        LG_ZONE_P2_LAB_EXT, LG_ZONE_MOOR_OF_ICIRRUS, 198u, 151u, 152u, 153u
    };
    size_t i;

    if (g_cached_ball_objcode != 0u) {
        return g_cached_ball_objcode;
    }
    if (gd != NULL && GAME_DATA_GetEventData != NULL &&
        ov010_EVENTDATA_SYSTEM_GetNpcHeaders != NULL &&
        ov010_EVENTDATA_SYSTEM_GetNpcCount != NULL) {
        void *evdata = GAME_DATA_GetEventData(gd);
        const struct LgMmdlHeader *hdrs =
            (evdata != NULL) ? (const struct LgMmdlHeader *)ov010_EVENTDATA_SYSTEM_GetNpcHeaders(evdata) : NULL;
        uint16_t cnt = (evdata != NULL) ? ov010_EVENTDATA_SYSTEM_GetNpcCount(evdata) : 0u;
        for (i = 0u; i < (size_t)cnt && hdrs != NULL; i++) {
            if (hdrs[i].eventId >= 7000u && hdrs[i].eventId <= 7999u && hdrs[i].objCode != 0u) {
                g_cached_ball_objcode = hdrs[i].objCode;
                return g_cached_ball_objcode;
            }
        }
    }
    for (i = 0u; i < sizeof(k_probe_zones) / sizeof(k_probe_zones[0]); i++) {
        uint16_t oc = find_pokeball_objcode_in_zone_arc(k_probe_zones[i]);
        if (oc != 0u) {
            g_cached_ball_objcode = oc;
            fprintf(stderr, "eidos: legendary: resolved Pokeball objCode=0x%04X from zone=%u\n",
                    (unsigned)oc, (unsigned)k_probe_zones[i]);
            return g_cached_ball_objcode;
        }
    }
    return 0u;
}

static const struct LgMmdlHeader *find_npc_header_by_script(void *gd, uint16_t scriptId)
{
    void *evdata;
    const struct LgMmdlHeader *hdrs;
    uint16_t cnt, i;

    if (gd == NULL || scriptId == 0u || GAME_DATA_GetEventData == NULL ||
        ov010_EVENTDATA_SYSTEM_GetNpcHeaders == NULL ||
        ov010_EVENTDATA_SYSTEM_GetNpcCount == NULL) {
        return NULL;
    }
    evdata = GAME_DATA_GetEventData(gd);
    if (evdata == NULL) {
        return NULL;
    }
    hdrs = (const struct LgMmdlHeader *)ov010_EVENTDATA_SYSTEM_GetNpcHeaders(evdata);
    cnt = ov010_EVENTDATA_SYSTEM_GetNpcCount(evdata);
    if (hdrs == NULL) {
        return NULL;
    }
    for (i = 0u; i < cnt; i++) {
        if (hdrs[i].eventId == scriptId) {
            return &hdrs[i];
        }
    }
    return NULL;
}

static int tile_occupied_by_mmdl(void *sys, int16_t gx, int16_t gz)
{
    uint32_t iter = 0u;
    void *m = NULL;
    struct LgVecFx32 pos;

    if (sys == NULL || ov010_FLDMMDL_SysSearchUseMmdl == NULL || ov010_FLDMMDL_GetPos == NULL) {
        return 0;
    }
    while (ov010_FLDMMDL_SysSearchUseMmdl(sys, &m, &iter) == 1) {
        int32_t mx, mz;
        if (m == NULL) continue;
        ov010_FLDMMDL_GetPos(m, &pos);
        mx = (pos.x >= 0) ? (pos.x / LG_TILE_FX) : -(((-pos.x) + 0xFFFF) / LG_TILE_FX);
        mz = (pos.z >= 0) ? (pos.z / LG_TILE_FX) : -(((-pos.z) + 0xFFFF) / LG_TILE_FX);
        if (mx == (int32_t)gx && mz == (int32_t)gz) {
            return 1;
        }
    }
    return 0;
}

static int query_walkable_tile(
    void *sys, void *mapper, int16_t gx, int16_t gz, int32_t ref_y,
    int16_t player_gx, int16_t player_gz, int32_t *out_y)
{
    struct LgVecFx32 qpos;
    struct LgMapHit hit;
    uint16_t flags;

    if (gx == player_gx && gz == player_gz) {
        return 0;
    }
    if (tile_occupied_by_mmdl(sys, gx, gz)) {
        return 0;
    }
    if (mapper == NULL || ov021_FIELD_G3D_MAPPER_QueryNearestHit == NULL) {
        *out_y = ref_y;
        return 1;
    }
    qpos.x = (int32_t)gx * LG_TILE_FX + (LG_TILE_FX / 2);
    qpos.y = ref_y;
    qpos.z = (int32_t)gz * LG_TILE_FX + (LG_TILE_FX / 2);
    memset(&hit, 0, sizeof(hit));
    if (ov021_FIELD_G3D_MAPPER_QueryNearestHit(mapper, &qpos, &hit) != 1) {
        return 0;
    }
    if (ov021_MAP_ATTR_IsPresent != NULL && !ov021_MAP_ATTR_IsPresent((uint32_t)hit.attr)) {
        return 0;
    }
    if (ov021_MAP_ATTR_GetFlags != NULL) {
        flags = ov021_MAP_ATTR_GetFlags((uint32_t)hit.attr);
        if ((flags & 1u) != 0u || (flags & 2u) != 0u) {
            return 0;
        }
    }
    if (hit.height - ref_y > 0x30000 || ref_y - hit.height > 0x30000) {
        return 0;
    }
    *out_y = hit.height;
    return 1;
}

static int pick_spawn_near(
    void *sys, void *mapper, int16_t anchor_x, int16_t anchor_z, int32_t ref_y,
    int16_t player_gx, int16_t player_gz, int include_anchor,
    int16_t *out_gx, int16_t *out_gz, int32_t *out_y)
{
    static const int8_t k_dx[] = { 0,  1, -1,  0,  0,  1, -1,  1, -1,  2, -2,  0,  0 };
    static const int8_t k_dz[] = { 0,  0,  0,  1, -1,  1,  1, -1, -1,  0,  0,  2, -2 };
    size_t start = include_anchor ? 0u : 1u;
    size_t i;

    for (i = start; i < sizeof(k_dx) / sizeof(k_dx[0]); i++) {
        int16_t cx = (int16_t)(anchor_x + k_dx[i]);
        int16_t cz = (int16_t)(anchor_z + k_dz[i]);
        int32_t ty = ref_y;
        if (query_walkable_tile(sys, mapper, cx, cz, ref_y, player_gx, player_gz, &ty)) {
            *out_gx = cx;
            *out_gz = cz;
            *out_y = ty;
            return 1;
        }
    }
    return 0;
}

static void lg_despawn(void *sys)
{
    void *existing;
    if (sys == NULL) {
        sys = g_lg_sys;
    }
    if (sys != NULL && ov010_FLDMMDL_DeleteMmdl != NULL) {
        if (g_lg_mmdl != NULL) {
            ov010_FLDMMDL_DeleteMmdl(g_lg_mmdl);
        } else if (g_lg_obj_id != 0u && ov010_FLDMMDL_SysSearchObjId != NULL) {
            existing = ov010_FLDMMDL_SysSearchObjId(sys, (uint32_t)g_lg_obj_id);
            if (existing != NULL) {
                ov010_FLDMMDL_DeleteMmdl(existing);
            }
        }
    }
    g_lg_mmdl = NULL;
    g_lg_zone = 0xFFFFu;
    g_lg_obj_id = 0u;
    g_lg_obj_code = 0u;
    g_lg_species = 0u;
    g_lg_kind = 0u;
}

void pokebw_legendary_on_delete_sys(void *mmdlSys)
{
    lg_despawn(mmdlSys);
    g_lg_sys = NULL;
    g_scanned_zone = 0xFFFFu;
    g_keldeo_script_id = 0u;
    g_meloetta_script_id = 0u;
    g_pending_repair_script = 0u;
}

void pokebw_legendary_force_reload(void *mmdlSys)
{
    lg_despawn(mmdlSys);
}

static int lg_tick_api_ready(void)
{
    return (GAMESYSTEM_GetGameData != NULL &&
            ov010_FLDMMDL_AddMmdl != NULL &&
            ov010_FLDMMDL_DeleteMmdl != NULL &&
            ov010_FLDMMDL_SysGetFreeMmdl != NULL &&
            ov010_FLDMMDL_SysSearchObjId != NULL &&
            ov010_FLDMMDL_SysGetFieldMap != NULL &&
            ov010_FLDMMDL_SysCheckDrawInit != NULL &&
            ov010_FLDMMDL_SysIsDrawEnable != NULL &&
            ov021_FIELDMAP_GetGameSystem != NULL &&
            ov021_FIELDMAP_GetZoneId != NULL &&
            ov021_FIELDMAP_GetFieldPlayer != NULL &&
            ov021_FIELDMAP_IsFieldPlayerCreated != NULL &&
            ov021_FIELD_PLAYER_GetPos != NULL);
}

static void lg_spawn_entity(
    void *sys, void *fm, void *gd, uint16_t zone_id,
    uint8_t kind, uint16_t obj_id, uint16_t obj_code, uint16_t species,
    int16_t anchor_x, int16_t anchor_z, int include_anchor)
{
    void *player;
    void *mapper;
    struct LgVecFx32 ppos;
    int16_t pgx, pgz, gx = anchor_x, gz = anchor_z;
    int32_t ty;
    struct LgMmdlHeader hdr;
    void *mmdl;

    if (obj_code == 0u || ov010_FLDMMDL_SysGetFreeMmdl(sys) == NULL) {
        return;
    }
    if (ov010_FLDMMDL_SysSearchObjId(sys, (uint32_t)obj_id) != NULL) {
        return;
    }
    player = ov021_FIELDMAP_GetFieldPlayer(fm);
    mapper = (ov021_FIELDMAP_GetG3dMapper != NULL) ? ov021_FIELDMAP_GetG3dMapper(fm) : NULL;
    if (player == NULL) {
        return;
    }
    ov021_FIELD_PLAYER_GetPos(player, &ppos);
    pgx = (int16_t)((ppos.x >= 0) ? (ppos.x / LG_TILE_FX) : -(((-ppos.x) + 0xFFFF) / LG_TILE_FX));
    pgz = (int16_t)((ppos.z >= 0) ? (ppos.z / LG_TILE_FX) : -(((-ppos.z) + 0xFFFF) / LG_TILE_FX));
    ty = ppos.y;

    if (!pick_spawn_near(sys, mapper, anchor_x, anchor_z, ppos.y, pgx, pgz,
                         include_anchor, &gx, &gz, &ty)) {
        if (!pick_spawn_near(sys, mapper, pgx, (int16_t)(pgz - 2), ppos.y, pgx, pgz,
                             1, &gx, &gz, &ty) &&
            !pick_spawn_near(sys, mapper, pgx, pgz, ppos.y, pgx, pgz,
                             0, &gx, &gz, &ty)) {
            return;
        }
    }

    (void)gd;
    memset(&hdr, 0, sizeof(hdr));
    hdr.objId = obj_id;
    hdr.objCode = obj_code;
    hdr.moveCode = 0u;
    hdr.eventId = 0xFFFFu;
    hdr.dirHeader = 1u; /* Facing South */
    hdr.posType = 0;
    hdr.pos[0] = (uint16_t)gx;
    hdr.pos[1] = (uint16_t)gz;
    memcpy(&hdr.pos[2], &ty, sizeof(ty));

    mmdl = ov010_FLDMMDL_AddMmdl(sys, &hdr, (int)zone_id);
    if (mmdl == NULL) {
        return;
    }
    if (ov010_FLDMMDL_SetStatusBitVanish != NULL) {
        ov010_FLDMMDL_SetStatusBitVanish(mmdl, 0);
    }
    if (ov010_FLDMMDL_SetStatusBitFellowHit != NULL) {
        ov010_FLDMMDL_SetStatusBitFellowHit(mmdl, 1); /* Solid: interact with A */
    }
    if (ov010_FLDMMDL_SetStatusBitHeightGetOff != NULL) {
        ov010_FLDMMDL_SetStatusBitHeightGetOff(mmdl, 1);
    }
    if (ov010_FLDMMDL_SetStatusBitAttrGetOff != NULL) {
        ov010_FLDMMDL_SetStatusBitAttrGetOff(mmdl, 1);
    }
    if (ov010_FLDMMDL_SetMoveBitAttrEffectOff != NULL) {
        ov010_FLDMMDL_SetMoveBitAttrEffectOff(mmdl, 1);
    }
    if (ov010_FLDMMDL_SetStatusBitZoneDeleteOff != NULL) {
        ov010_FLDMMDL_SetStatusBitZoneDeleteOff(mmdl, 0);
    }

    g_lg_sys = sys;
    g_lg_mmdl = mmdl;
    g_lg_zone = zone_id;
    g_lg_obj_id = obj_id;
    g_lg_obj_code = obj_code;
    g_lg_species = species;
    g_lg_kind = kind;
    g_lg_gx = gx;
    g_lg_gz = gz;
    g_lg_pos.x = (int32_t)gx * LG_TILE_FX + (LG_TILE_FX / 2);
    g_lg_pos.y = ty;
    g_lg_pos.z = (int32_t)gz * LG_TILE_FX + (LG_TILE_FX / 2);

    fprintf(stderr, "eidos: legendary: spawned kind=%u species=%u objCode=0x%04X at (%d,%d) zone=%u\n",
            (unsigned)kind, (unsigned)species, (unsigned)obj_code, (int)gx, (int)gz, (unsigned)zone_id);
}

void pokebw_legendary_tick(void *mmdlSys)
{
    void *fm, *gsys, *gd, *comm;
    uint16_t zone_id;
    uint8_t want_kind = 0u;
    uint16_t want_species = 0u, want_obj_id = 0u, want_obj_code = 0u;
    int16_t anchor_x = 0, anchor_z = 0;
    int include_anchor = 1;

    if (mmdlSys == NULL || !lg_tick_api_ready()) {
        return;
    }
    g_lg_sys = mmdlSys;

    if (ov010_FLDMMDL_SysCheckDrawInit(mmdlSys) != 1 ||
        ov010_FLDMMDL_SysIsDrawEnable(mmdlSys) != 1) {
        return;
    }
    fm = ov010_FLDMMDL_SysGetFieldMap(mmdlSys);
    if (fm == NULL || ov021_FIELDMAP_IsFieldPlayerCreated(fm) != 1) {
        return;
    }
    zone_id = ov021_FIELDMAP_GetZoneId(fm);
    if (ov021_FIELDMAP_IsMmdlDrawEnabled != NULL && ov021_FIELDMAP_IsMmdlDrawEnabled((int)zone_id) == 0) {
        return;
    }
    if ((ZONEDATA_IsUnionRoom != NULL && ZONEDATA_IsUnionRoom(zone_id) != 0u) ||
        (ZONEDATA_IsNormalFieldZone != NULL && ZONEDATA_IsNormalFieldZone(zone_id) == 0u)) {
        return;
    }
    gsys = ov021_FIELDMAP_GetGameSystem(fm);
    gd = (gsys != NULL) ? GAMESYSTEM_GetGameData(gsys) : NULL;
    if (gd == NULL || (GAME_DATA_IsSaving != NULL && GAME_DATA_IsSaving(gd) != 0u)) {
        return;
    }
    if (GAMESYSTEM_GetGameComm != NULL && GAME_COMM_GetKind != NULL) {
        comm = GAMESYSTEM_GetGameComm(gsys);
        if (comm != NULL && GAME_COMM_GetKind(comm) != 0u) {
            return;
        }
    }
    if (WIPE_SYS_EndCheck != NULL && WIPE_SYS_EndCheck() == 0u) {
        return;
    }
    if (ov021_FIELDMAP_IsEventActive != NULL && ov021_FIELDMAP_IsEventActive(fm) != 0) {
        return;
    }

    /* Post-battle resolution for Dudley (trainer 526) in P2 Lab */
    if (g_dudley_battle_active) {
        uint32_t res = (GAME_DATA_GetLastBattleResult != NULL) ? GAME_DATA_GetLastBattleResult(gd) : 0u;
        g_dudley_battle_active = 0;
        if (zone_id == LG_ZONE_P2_LAB && res == 1u &&
            !lg_flag_is_set(gd, LG_FLAG_GENESECT_CAUGHT)) {
            lg_flag_set(gd, LG_FLAG_GENESECT_BALL);
            fprintf(stderr, "eidos: legendary: Dudley defeated in P2 Lab -> Genesect Poke Ball dropped!\n");
        }
    }

    if (g_lg_mmdl != NULL && g_lg_zone != zone_id) {
        lg_despawn(mmdlSys);
    }

    discover_zone_event_scripts(gd, zone_id);
    repair_existing_caught_legendaries(gd, mmdlSys, zone_id);

    if (zone_id == LG_ZONE_P2_LAB &&
        lg_flag_is_set(gd, LG_FLAG_GENESECT_BALL) &&
        !lg_flag_is_set(gd, LG_FLAG_GENESECT_CAUGHT)) {
        want_kind = LG_KIND_GENESECT_BALL;
        want_species = LG_SPECIES_GENESECT;
        want_obj_id = LG_OBJ_ID_BALL;
        want_obj_code = resolve_pokeball_objcode(gd);
        anchor_x = 4;
        anchor_z = 2;
        include_anchor = 1;
        if (GAME_DATA_GetEventData != NULL &&
            ov010_EVENTDATA_SYSTEM_GetNpcHeaders != NULL &&
            ov010_EVENTDATA_SYSTEM_GetNpcCount != NULL) {
            void *evdata = GAME_DATA_GetEventData(gd);
            const struct LgMmdlHeader *hdrs =
                (evdata != NULL)
                    ? (const struct LgMmdlHeader *)ov010_EVENTDATA_SYSTEM_GetNpcHeaders(evdata)
                    : NULL;
            uint16_t cnt = (evdata != NULL) ? ov010_EVENTDATA_SYSTEM_GetNpcCount(evdata) : 0u;
            if (hdrs != NULL && cnt > 0u) {
                anchor_x = (int16_t)hdrs[0].pos[0];
                anchor_z = (int16_t)hdrs[0].pos[1];
                include_anchor = 0;
            }
        }
    } else if (zone_id == LG_ZONE_MOOR_OF_ICIRRUS &&
               lg_quest_active(gd, LG_CARD_ID_KELDEO, LG_FLAG_KELDEO_QUEST, LG_FLAG_KELDEO_CAUGHT) &&
               party_has_swords_trio(gd)) {
        const struct LgMmdlHeader *npc = find_npc_header_by_script(gd, g_keldeo_script_id);
        want_kind = LG_KIND_KELDEO;
        want_species = LG_SPECIES_KELDEO;
        want_obj_id = LG_OBJ_ID_STATIC;
        want_obj_code = pokebw_ow_sprite_objcode(LG_SPECIES_KELDEO, 0u, 0);
        if (npc != NULL) {
            anchor_x = (int16_t)npc->pos[0];
            anchor_z = (int16_t)npc->pos[1];
            include_anchor = 0;
        } else {
            void *pl = ov021_FIELDMAP_GetFieldPlayer(fm);
            struct LgVecFx32 pp;
            ov021_FIELD_PLAYER_GetPos(pl, &pp);
            anchor_x = (int16_t)(pp.x / LG_TILE_FX);
            anchor_z = (int16_t)((pp.z / LG_TILE_FX) - 2);
            include_anchor = 1;
        }
    } else if (g_meloetta_script_id != 0u &&
               lg_quest_active(gd, LG_CARD_ID_MELOETTA, LG_FLAG_MELOETTA_QUEST, LG_FLAG_MELOETTA_CAUGHT)) {
        const struct LgMmdlHeader *npc = find_npc_header_by_script(gd, g_meloetta_script_id);
        want_kind = LG_KIND_MELOETTA;
        want_species = LG_SPECIES_MELOETTA;
        want_obj_id = LG_OBJ_ID_STATIC;
        want_obj_code = pokebw_ow_sprite_objcode(LG_SPECIES_MELOETTA, 0u, 0);
        if (npc != NULL) {
            anchor_x = (int16_t)npc->pos[0];
            anchor_z = (int16_t)npc->pos[1];
            include_anchor = 0;
        } else {
            void *pl = ov021_FIELDMAP_GetFieldPlayer(fm);
            struct LgVecFx32 pp;
            ov021_FIELD_PLAYER_GetPos(pl, &pp);
            anchor_x = (int16_t)(pp.x / LG_TILE_FX);
            anchor_z = (int16_t)((pp.z / LG_TILE_FX) - 2);
            include_anchor = 1;
        }
    } else if (zone_id == LG_ZONE_DRAGONSPIRAL_SUMMIT &&
               compute_postgame(gd) &&
               bw_pokebw_setting(POKEBW_SET_CATCH_EM_ALL) != 0 &&
               !lg_flag_is_set(gd, LG_FLAG_OPP_DRAGON_CAUGHT)) {
        uint16_t dragon = pokebw_events_is_white() ? LG_SPECIES_RESHIRAM : LG_SPECIES_ZEKROM;
        want_kind = LG_KIND_DRAGON;
        want_species = dragon;
        want_obj_id = LG_OBJ_ID_STATIC;
        want_obj_code = pokebw_ow_sprite_objcode(dragon, 0u, 0);
        anchor_x = 16;
        anchor_z = 12;
        include_anchor = 1;
    }

    if (want_kind == 0u) {
        if (g_lg_mmdl != NULL) {
            lg_despawn(mmdlSys);
        }
        return;
    }

    if (g_lg_mmdl != NULL) {
        if (g_lg_kind == want_kind && g_lg_species == want_species &&
            g_lg_obj_code == want_obj_code && g_lg_zone == zone_id) {
            return;
        }
        lg_despawn(mmdlSys);
    }

    lg_spawn_entity(
        mmdlSys, fm, gd, zone_id, want_kind, want_obj_id, want_obj_code, want_species,
        anchor_x, anchor_z, include_anchor);
}

/* ------------------------------------------------------------------ */
/* Mailman Event Stamping (Preserves Thrown Ball / IVs / Nature)      */
/* ------------------------------------------------------------------ */

static void stamp_party_mailman_metadata(
    void *partyMon, uint32_t ot_id, const char *ot_name, uint16_t met_loc,
    const uint16_t moves[4], uint32_t ribbon_param)
{
    uint16_t u16_ot[8];
    uint32_t yr = 26u, mo = 12u, dy = 21u;
    int i;

    if (partyMon == NULL || POKE_TOOL_SetPartyValue == NULL ||
        POKE_TOOL_CastToBoxParam == NULL || SAVE_EVENT_WriteWithDate == NULL) {
        return;
    }
    ascii_to_utf16(u16_ot, ot_name);
    today_nds_date(&yr, &mo, &dy);

    POKE_TOOL_SetPartyValue(partyMon, LG_PARAM_OT_ID, (uintptr_t)ot_id);
    POKE_TOOL_SetPartyValue(partyMon, LG_PARAM_OT_NAME, (uintptr_t)u16_ot);
    POKE_TOOL_SetPartyValue(partyMon, LG_PARAM_OT_GENDER, 0u);
    POKE_TOOL_SetPartyValue(partyMon, LG_PARAM_EGG_YEAR, 0u);
    POKE_TOOL_SetPartyValue(partyMon, LG_PARAM_EGG_MONTH, 0u);
    POKE_TOOL_SetPartyValue(partyMon, LG_PARAM_EGG_DAY, 0u);
    POKE_TOOL_SetPartyValue(partyMon, LG_PARAM_EGG_LOC, 0u);
    if (ribbon_param != 0u) {
        POKE_TOOL_SetPartyValue(partyMon, ribbon_param, 1u);
    }
    if (moves != NULL && POKE_TOOL_SetMoveSlot != NULL && POKE_TOOL_RecoverAllPP != NULL) {
        for (i = 0; i < 4; i++) {
            POKE_TOOL_SetMoveSlot(partyMon, moves[i], (uint32_t)i);
        }
        POKE_TOOL_RecoverAllPP(partyMon);
    }
    SAVE_EVENT_WriteWithDate(POKE_TOOL_CastToBoxParam(partyMon), met_loc, yr, mo, dy);
    if (POKE_TOOL_RecalcParam != NULL) {
        POKE_TOOL_RecalcParam(partyMon);
    }
}

static void stamp_box_mailman_metadata(
    void *boxMon, uint32_t ot_id, const char *ot_name, uint16_t met_loc,
    const uint16_t moves[4], uint32_t ribbon_param)
{
    uint16_t u16_ot[8];
    uint32_t yr = 26u, mo = 12u, dy = 21u;
    int i;

    if (boxMon == NULL || POKE_TOOL_SetBoxValue == NULL || SAVE_EVENT_WriteWithDate == NULL) {
        return;
    }
    ascii_to_utf16(u16_ot, ot_name);
    today_nds_date(&yr, &mo, &dy);

    POKE_TOOL_SetBoxValue(boxMon, LG_PARAM_OT_ID, (uintptr_t)ot_id);
    POKE_TOOL_SetBoxValue(boxMon, LG_PARAM_OT_NAME, (uintptr_t)u16_ot);
    POKE_TOOL_SetBoxValue(boxMon, LG_PARAM_OT_GENDER, 0u);
    POKE_TOOL_SetBoxValue(boxMon, LG_PARAM_EGG_YEAR, 0u);
    POKE_TOOL_SetBoxValue(boxMon, LG_PARAM_EGG_MONTH, 0u);
    POKE_TOOL_SetBoxValue(boxMon, LG_PARAM_EGG_DAY, 0u);
    POKE_TOOL_SetBoxValue(boxMon, LG_PARAM_EGG_LOC, 0u);
    if (ribbon_param != 0u) {
        POKE_TOOL_SetBoxValue(boxMon, ribbon_param, 1u);
    }
    if (moves != NULL && POKE_TOOL_SetBoxMoveSlot != NULL && POKE_TOOL_RecoverBoxAllPP != NULL) {
        for (i = 0; i < 4; i++) {
            POKE_TOOL_SetBoxMoveSlot(boxMon, moves[i], (uint32_t)i);
        }
        POKE_TOOL_RecoverBoxAllPP(boxMon);
    }
    SAVE_EVENT_WriteWithDate(boxMon, met_loc, yr, mo, dy);
}

static void stamp_event_species_params(
    uint16_t species, void *targetMon, int is_party)
{
    static const uint16_t k_keldeo_moves[4]   = { 453u, 43u, 24u, 61u };
    static const uint16_t k_meloetta_moves[4] = { 496u, 298u, 94u, 370u };

    uint32_t ot_id = 0x00000C1Eu;
    const char *ot_name = "SPR2012";
    uint16_t met_loc = 40006u;
    const uint16_t *moves = NULL;

    if (species == LG_SPECIES_KELDEO) {
        ot_id = 0x00002050u;
        ot_name = "SMR2012";
        met_loc = 40001u;
        moves = k_keldeo_moves;
    } else if (species == LG_SPECIES_MELOETTA) {
        ot_id = 0x00000BC5u;
        ot_name = "SPR2013";
        met_loc = 40001u;
        moves = k_meloetta_moves;
    }

    if (is_party) {
        stamp_party_mailman_metadata(
            targetMon, ot_id, ot_name, met_loc, moves, LG_PARAM_RIBBON_WISHING);
    } else {
        stamp_box_mailman_metadata(
            targetMon, ot_id, ot_name, met_loc, moves, LG_PARAM_RIBBON_WISHING);
    }
}

static void snapshot_pre_catch_slots(
    void *gd, uint32_t *out_party_cnt, uint32_t box_mask[LG_MAX_BOXES])
{
    void *party;
    void *boxMgr;
    uint32_t b, s, usable;

    *out_party_cnt = 0u;
    memset(box_mask, 0, LG_MAX_BOXES * sizeof(uint32_t));
    if (gd == NULL) {
        return;
    }
    if (GAME_DATA_GetMyParty != NULL && POKEPARTY_GetCount != NULL) {
        party = GAME_DATA_GetMyParty(gd);
        if (party != NULL) {
            *out_party_cnt = POKEPARTY_GetCount(party);
        }
    }
    if (GAME_DATA_GetBoxManager != NULL && BOX_SAVEDATA_GetBoxPokemon != NULL &&
        POKE_TOOL_GetBoxValue != NULL) {
        boxMgr = GAME_DATA_GetBoxManager(gd);
        usable = (boxMgr != NULL && BOX_SAVEDATA_GetUsableBoxCount != NULL)
                     ? (uint32_t)BOX_SAVEDATA_GetUsableBoxCount(boxMgr)
                     : LG_MAX_BOXES;
        if (usable > LG_MAX_BOXES) usable = LG_MAX_BOXES;
        for (b = 0u; b < usable; b++) {
            const uint8_t *boxMons = (boxMgr != NULL) ? (const uint8_t *)BOX_SAVEDATA_GetBoxPokemon(boxMgr, b) : NULL;
            if (boxMons == NULL) continue;
            for (s = 0u; s < LG_BOX_MONS_PER_BOX; s++) {
                void *mon = (void *)(boxMons + s * LG_BOX_MON_SIZE);
                if (POKE_TOOL_GetBoxValue(mon, LG_PARAM_SPECIES_EXISTS, 0u) != 0u) {
                    box_mask[b] |= (1u << s);
                }
            }
        }
    }
}

static int apply_post_catch_stamp(
    void *gd, uint16_t expected_species,
    uint32_t pre_party_cnt, const uint32_t pre_box_mask[LG_MAX_BOXES],
    int *out_in_party)
{
    void *party;
    void *boxMgr;
    uint32_t cnt, usable, b, s;

    if (out_in_party != NULL) {
        *out_in_party = 0;
    }
    if (gd == NULL) {
        return 0;
    }
    if (GAME_DATA_GetMyParty != NULL && POKEPARTY_GetCount != NULL &&
        POKEPARTY_GetMember != NULL && POKE_TOOL_GetPartyValue != NULL) {
        party = GAME_DATA_GetMyParty(gd);
        if (party != NULL) {
            cnt = POKEPARTY_GetCount(party);
            if (cnt > pre_party_cnt && pre_party_cnt < 6u) {
                void *mon = POKEPARTY_GetMember(party, pre_party_cnt);
                if (mon != NULL &&
                    POKE_TOOL_GetPartyValue(mon, LG_PARAM_SPECIES, 0u) == expected_species) {
                    stamp_event_species_params(expected_species, mon, 1);
                    if (out_in_party != NULL) *out_in_party = 1;
                    return 1;
                }
            }
        }
    }
    if (GAME_DATA_GetBoxManager != NULL && BOX_SAVEDATA_GetBoxPokemon != NULL &&
        POKE_TOOL_GetBoxValue != NULL) {
        boxMgr = GAME_DATA_GetBoxManager(gd);
        usable = (boxMgr != NULL && BOX_SAVEDATA_GetUsableBoxCount != NULL)
                     ? (uint32_t)BOX_SAVEDATA_GetUsableBoxCount(boxMgr)
                     : LG_MAX_BOXES;
        if (usable > LG_MAX_BOXES) usable = LG_MAX_BOXES;
        for (b = 0u; b < usable; b++) {
            const uint8_t *boxMons = (boxMgr != NULL) ? (const uint8_t *)BOX_SAVEDATA_GetBoxPokemon(boxMgr, b) : NULL;
            if (boxMons == NULL) continue;
            for (s = 0u; s < LG_BOX_MONS_PER_BOX; s++) {
                void *mon;
                if ((pre_box_mask[b] & (1u << s)) != 0u) continue;
                mon = (void *)(boxMons + s * LG_BOX_MON_SIZE);
                if (POKE_TOOL_GetBoxValue(mon, LG_PARAM_SPECIES_EXISTS, 0u) != 0u &&
                    POKE_TOOL_GetBoxValue(mon, LG_PARAM_SPECIES, 0u) == expected_species) {
                    stamp_event_species_params(expected_species, mon, 0);
                    return 1;
                }
            }
        }
    }
    return 0;
}

static void *find_owned_non_egg_species(
    void *gd, uint16_t species, int require_summit_met_loc, int *out_is_party)
{
    void *party;
    void *boxMgr;
    uint32_t cnt, i, usable, b, s;
    uint32_t summit_place = (ZONEDATA_GetPlaceNameId != NULL)
                                ? ZONEDATA_GetPlaceNameId(LG_ZONE_DRAGONSPIRAL_SUMMIT)
                                : LG_ZONE_DRAGONSPIRAL_SUMMIT;

    if (out_is_party != NULL) {
        *out_is_party = 0;
    }
    if (gd == NULL || species == 0u) {
        return NULL;
    }
    if (GAME_DATA_GetMyParty != NULL && POKEPARTY_GetCount != NULL &&
        POKEPARTY_GetMember != NULL && POKE_TOOL_GetPartyValue != NULL) {
        party = GAME_DATA_GetMyParty(gd);
        if (party != NULL) {
            cnt = POKEPARTY_GetCount(party);
            if (cnt > 6u) cnt = 6u;
            for (i = 0u; i < cnt; i++) {
                void *mon = POKEPARTY_GetMember(party, i);
                if (mon == NULL ||
                    POKE_TOOL_GetPartyValue(mon, LG_PARAM_IS_EGG, 0u) != 0u ||
                    POKE_TOOL_GetPartyValue(mon, LG_PARAM_SPECIES, 0u) != species) {
                    continue;
                }
                if (require_summit_met_loc) {
                    uint32_t ml = POKE_TOOL_GetPartyValue(mon, LG_PARAM_MET_LOC, 0u);
                    if (POKE_TOOL_GetPartyValue(mon, LG_PARAM_FATEFUL, 0u) != 0u ||
                        (ml != summit_place && ml != LG_ZONE_DRAGONSPIRAL_SUMMIT)) {
                        continue;
                    }
                }
                if (out_is_party != NULL) *out_is_party = 1;
                return mon;
            }
        }
    }
    if (GAME_DATA_GetBoxManager != NULL && BOX_SAVEDATA_GetBoxPokemon != NULL &&
        POKE_TOOL_GetBoxValue != NULL) {
        boxMgr = GAME_DATA_GetBoxManager(gd);
        usable = (boxMgr != NULL && BOX_SAVEDATA_GetUsableBoxCount != NULL)
                     ? (uint32_t)BOX_SAVEDATA_GetUsableBoxCount(boxMgr)
                     : LG_MAX_BOXES;
        if (usable > LG_MAX_BOXES) usable = LG_MAX_BOXES;
        for (b = 0u; b < usable; b++) {
            const uint8_t *boxMons = (boxMgr != NULL) ? (const uint8_t *)BOX_SAVEDATA_GetBoxPokemon(boxMgr, b) : NULL;
            if (boxMons == NULL) continue;
            for (s = 0u; s < LG_BOX_MONS_PER_BOX; s++) {
                void *mon = (void *)(boxMons + s * LG_BOX_MON_SIZE);
                if (POKE_TOOL_GetBoxValue(mon, LG_PARAM_SPECIES_EXISTS, 0u) == 0u ||
                    POKE_TOOL_GetBoxValue(mon, LG_PARAM_IS_EGG, 0u) != 0u ||
                    POKE_TOOL_GetBoxValue(mon, LG_PARAM_SPECIES, 0u) != species) {
                    continue;
                }
                if (require_summit_met_loc) {
                    uint32_t ml = POKE_TOOL_GetBoxValue(mon, LG_PARAM_MET_LOC, 0u);
                    if (POKE_TOOL_GetBoxValue(mon, LG_PARAM_FATEFUL, 0u) != 0u ||
                        (ml != summit_place && ml != LG_ZONE_DRAGONSPIRAL_SUMMIT)) {
                        continue;
                    }
                }
                return mon;
            }
        }
    }
    return NULL;
}

static uint32_t read_mon_fateful(void *mon, int is_party)
{
    if (mon == NULL) return 0u;
    if (is_party && POKE_TOOL_GetPartyValue != NULL) {
        return POKE_TOOL_GetPartyValue(mon, LG_PARAM_FATEFUL, 0u);
    }
    if (!is_party && POKE_TOOL_GetBoxValue != NULL) {
        return POKE_TOOL_GetBoxValue(mon, LG_PARAM_FATEFUL, 0u);
    }
    return 0u;
}

static void repair_existing_caught_legendaries(void *gd, void *mmdlSys, uint16_t zone_id)
{
    int in_party = 0;
    void *mon;

    if (gd == NULL) {
        return;
    }

    if (lg_quest_active(gd, LG_CARD_ID_KELDEO, LG_FLAG_KELDEO_QUEST, LG_FLAG_KELDEO_CAUGHT)) {
        mon = find_owned_non_egg_species(gd, LG_SPECIES_KELDEO, 0, &in_party);
        if (mon != NULL) {
            if (read_mon_fateful(mon, in_party) == 0u) {
                stamp_event_species_params(LG_SPECIES_KELDEO, mon, in_party);
            }
            lg_flag_set(gd, LG_FLAG_KELDEO_CAUGHT);
            lg_despawn(mmdlSys);
            fprintf(stderr, "eidos: legendary: auto-repaired caught Keldeo (in_party=%d)\n", in_party);
            if (zone_id == LG_ZONE_MOOR_OF_ICIRRUS && in_party &&
                party_has_swords_trio(gd) && g_keldeo_script_id != 0u) {
                g_pending_repair_script = LG_KIND_KELDEO;
            }
        }
    }

    if (lg_quest_active(gd, LG_CARD_ID_MELOETTA, LG_FLAG_MELOETTA_QUEST, LG_FLAG_MELOETTA_CAUGHT)) {
        mon = find_owned_non_egg_species(gd, LG_SPECIES_MELOETTA, 0, &in_party);
        if (mon != NULL) {
            if (read_mon_fateful(mon, in_party) == 0u) {
                stamp_event_species_params(LG_SPECIES_MELOETTA, mon, in_party);
            }
            lg_flag_set(gd, LG_FLAG_MELOETTA_CAUGHT);
            lg_despawn(mmdlSys);
            fprintf(stderr, "eidos: legendary: auto-repaired caught Meloetta (in_party=%d)\n", in_party);
            if (in_party && g_meloetta_script_id != 0u) {
                g_pending_repair_script = LG_KIND_MELOETTA;
            }
        }
    }

    if (compute_postgame(gd) && bw_pokebw_setting(POKEBW_SET_CATCH_EM_ALL) != 0 &&
        !lg_flag_is_set(gd, LG_FLAG_OPP_DRAGON_CAUGHT)) {
        uint16_t opp_dragon = pokebw_events_is_white() ? LG_SPECIES_RESHIRAM : LG_SPECIES_ZEKROM;
        mon = find_owned_non_egg_species(gd, opp_dragon, 1, &in_party);
        if (mon != NULL) {
            stamp_event_species_params(opp_dragon, mon, in_party);
            lg_flag_set(gd, LG_FLAG_OPP_DRAGON_CAUGHT);
            lg_despawn(mmdlSys);
            fprintf(stderr, "eidos: legendary: auto-repaired caught summit dragon species=%u (in_party=%d)\n",
                    (unsigned)opp_dragon, in_party);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Deliveryman Quest Clue Event                                       */
/* ------------------------------------------------------------------ */

struct PokebwDeliveryWork {
    void    *gameSystem;
    void    *fieldMap;
    void    *targetMmdl;
    void    *msgBg;
    void    *sysWin;
    void    *msgBuf;
    uint16_t heapId;
    uint16_t cardId;
    uint32_t cardSlot;
    int      paused;
    int      wait;
};

static int delivery_msg_api_ready(void)
{
    return (GAMESYSTEM_GetGameData != NULL &&
            GAMESYSTEM_GetFieldMap != NULL &&
            GAME_DATA_GetSaveControl != NULL &&
            GAME_EVENT_Create != NULL &&
            GAME_EVENT_GetWork != NULL &&
            STRBUF_Create != NULL &&
            STRBUF_Delete != NULL &&
            STRBUF_Clear != NULL &&
            STRBUF_AppendChar != NULL &&
            KEY_GetTrg != NULL &&
            GFL_USE_PlaySeDefaultVolume != NULL &&
            ov010_FLDMMDL_SysPauseMove != NULL &&
            ov010_FLDMMDL_SysResumeMove != NULL &&
            ov010_FLDMMDL_GetObjCode != NULL &&
            ov021_FIELDMAP_GetMsgBg != NULL &&
            ov021_FIELDMAP_GetMmdlSys != NULL &&
            ov021_FIELDMAP_GetHeapId != NULL &&
            ov021_PDW_POSTMAN_FindMysteryCard != NULL &&
            MYSTERY_DATA_Load != NULL &&
            MYSTERY_DATA_SetCardReceived != NULL &&
            MYSTERY_DATA_SetEventFlag != NULL &&
            ov021_FIELD_MSGBG_CreateBottomSysWin != NULL &&
            ov021_FIELD_MSGBG_DeleteSysWin != NULL &&
            ov021_FIELD_MSGBG_ClearSysWin != NULL &&
            ov021_FIELD_MSGBG_SysWinPrintStr != NULL &&
            ov021_FIELD_MSGBG_SysWinMain != NULL &&
            ov021_FIELD_MSGBG_SysWinDrawCursor != NULL);
}

static int delivery_quest_event_main(void *event, int *seq, void *workPtr)
{
    struct PokebwDeliveryWork *w = (struct PokebwDeliveryWork *)workPtr;
    (void)event;
    if (w == NULL) {
        return 1;
    }

    switch (*seq) {
    case 0: {
        void *mmdlSys = ov021_FIELDMAP_GetMmdlSys(w->fieldMap);
        const char *p1;

        if (mmdlSys != NULL) {
            ov010_FLDMMDL_SysPauseMove(mmdlSys);
            w->paused = 1;
        }
        if (w->targetMmdl != NULL && ov021_FIELDMAP_GetFieldPlayer != NULL &&
            ov021_FIELD_PLAYER_GetMmdl != NULL && ov010_FLDMMDL_GetDirDisp != NULL &&
            ov010_FLDMMDL_SetDirDispCheckPause != NULL) {
            void *pl = ov021_FIELDMAP_GetFieldPlayer(w->fieldMap);
            void *pm = (pl != NULL) ? ov021_FIELD_PLAYER_GetMmdl(pl) : NULL;
            if (pm != NULL) {
                uint16_t pdir = ov010_FLDMMDL_GetDirDisp(pm);
                ov010_FLDMMDL_SetDirDispCheckPause(w->targetMmdl, (int)(pdir ^ 1u));
            }
        }
        GFL_USE_PlaySeDefaultVolume(LG_SE_DECIDE);
        w->msgBg = ov021_FIELDMAP_GetMsgBg(w->fieldMap);
        if (w->msgBg == NULL) {
            *seq = 5;
            break;
        }
        w->msgBuf = STRBUF_Create(0x140u, w->heapId);
        w->sysWin = ov021_FIELD_MSGBG_CreateBottomSysWin(w->msgBg, NULL);
        if (w->msgBuf == NULL || w->sysWin == NULL) {
            *seq = 5;
            break;
        }
        if (w->cardId == LG_CARD_ID_KELDEO) {
            p1 = "Good evening! I have a special\nMythical quest letter for you!";
        } else if (w->cardId == LG_CARD_ID_MELOETTA) {
            p1 = "Good evening! I have a special\nMythical invitation for you!";
        } else {
            p1 = "Good evening! I have an urgent\nMythical tip for you!";
        }
        lg_strbuf_set_ascii(w->msgBuf, p1);
        ov021_FIELD_MSGBG_SysWinPrintStr(w->sysWin, 0u, 0u, w->msgBuf);
        *seq = 1;
        break;
    }
    case 1:
        if (ov021_FIELD_MSGBG_SysWinMain(w->sysWin) == 1u) {
            w->wait = 8;
            *seq = 2;
        }
        break;
    case 2: {
        int touch = (TOUCHPANEL_GetTrg != NULL && TOUCHPANEL_GetTrg() != 0);
        ov021_FIELD_MSGBG_SysWinDrawCursor(w->sysWin);
        if (w->wait > 0) {
            w->wait--;
        } else if ((KEY_GetTrg() & 0x0003u) != 0u || touch) {
            void *gd = GAMESYSTEM_GetGameData(w->gameSystem);
            struct LgMysteryData md;
            const char *p2;

            GFL_USE_PlaySeDefaultVolume(LG_SE_DECIDE);
            if (open_mystery_data(gd, &md)) {
                MYSTERY_DATA_SetCardReceived(&md, w->cardSlot);
                if (w->cardId == LG_CARD_ID_KELDEO) {
                    MYSTERY_DATA_SetEventFlag(&md, LG_FLAG_KELDEO_QUEST);
                } else if (w->cardId == LG_CARD_ID_MELOETTA) {
                    MYSTERY_DATA_SetEventFlag(&md, LG_FLAG_MELOETTA_QUEST);
                } else {
                    MYSTERY_DATA_SetEventFlag(&md, LG_FLAG_GENESECT_QUEST);
                }
                pokebw_gear_mark_dirty();
            }
            if (w->cardId == LG_CARD_ID_KELDEO) {
                p2 = "\"Bring Cobalion, Terrakion &\nVirizion to Moor of Icirrus.\nKeldeo awaits your challenge!\"";
            } else if (w->cardId == LG_CARD_ID_MELOETTA) {
                p2 = "\"Visit Cafe Sonata in Castelia's\nNarrow Street! Meloetta awaits\nyour encore performance!\"";
            } else {
                p2 = "\"Investigate P2 Laboratory!\nA Plasma Scientist has revived\nGenesect in secret!\"";
            }
            ov021_FIELD_MSGBG_ClearSysWin(w->sysWin);
            lg_strbuf_set_ascii(w->msgBuf, p2);
            ov021_FIELD_MSGBG_SysWinPrintStr(w->sysWin, 0u, 0u, w->msgBuf);
            *seq = 3;
        }
        break;
    }
    case 3:
        if (ov021_FIELD_MSGBG_SysWinMain(w->sysWin) == 1u) {
            w->wait = 10;
            *seq = 4;
        }
        break;
    case 4: {
        int touch = (TOUCHPANEL_GetTrg != NULL && TOUCHPANEL_GetTrg() != 0);
        ov021_FIELD_MSGBG_SysWinDrawCursor(w->sysWin);
        if (w->wait > 0) {
            w->wait--;
        } else if ((KEY_GetTrg() & 0x0003u) != 0u || touch) {
            GFL_USE_PlaySeDefaultVolume(LG_SE_DECIDE);
            *seq = 5;
        }
        break;
    }
    case 5:
    default:
        if (w->sysWin != NULL) {
            ov021_FIELD_MSGBG_DeleteSysWin(w->sysWin);
            w->sysWin = NULL;
        }
        if (w->msgBuf != NULL) {
            STRBUF_Delete(w->msgBuf);
            w->msgBuf = NULL;
        }
        if (w->paused && w->fieldMap != NULL) {
            void *mmdlSys = ov021_FIELDMAP_GetMmdlSys(w->fieldMap);
            if (mmdlSys != NULL) {
                ov010_FLDMMDL_SysResumeMove(mmdlSys);
            }
            w->paused = 0;
        }
        return 1;
    }
    return 0;
}

void *pokebw_legendary_try_deliveryman(
    void *fieldSys, uint16_t scriptId, void *target, int reserved)
{
    void *gd, *fm;
    struct LgMysteryData md;
    uint8_t card[LG_CARD_BYTES];
    int card_slot = -1;
    void *found;
    uint16_t card_id;
    void *ev;

    (void)scriptId;
    (void)reserved;
    if (fieldSys == NULL || target == NULL || !delivery_msg_api_ready()) {
        return NULL;
    }
    if (ov010_FLDMMDL_GetObjCode(target) != LG_DELIVERY_OBJ_CODE) {
        return NULL;
    }
    gd = GAMESYSTEM_GetGameData(fieldSys);
    fm = GAMESYSTEM_GetFieldMap(fieldSys);
    if (gd == NULL || fm == NULL || !open_mystery_data(gd, &md)) {
        return NULL;
    }
    memset(card, 0, sizeof(card));
    found = ov021_PDW_POSTMAN_FindMysteryCard(&md, &card_slot, card);
    if (found == NULL || card_slot < 0) {
        return NULL;
    }
    card_id = rd16_le(card + 0xB0u);
    if (card_id != LG_CARD_ID_KELDEO && card_id != LG_CARD_ID_MELOETTA &&
        card_id != LG_CARD_ID_GENESECT) {
        return NULL; /* Keep Liberty Pass (1001) and other cards untouched */
    }

    ev = GAME_EVENT_Create(
        fieldSys, NULL, delivery_quest_event_main, (uint32_t)sizeof(struct PokebwDeliveryWork));
    if (ev != NULL) {
        struct PokebwDeliveryWork *w = (struct PokebwDeliveryWork *)GAME_EVENT_GetWork(ev);
        if (w != NULL) {
            w->gameSystem = fieldSys;
            w->fieldMap = fm;
            w->targetMmdl = target;
            w->heapId = ov021_FIELDMAP_GetHeapId(fm);
            w->cardId = card_id;
            w->cardSlot = (uint32_t)card_slot;
        }
    }
    return ev;
}

/* ------------------------------------------------------------------ */
/* Static Battle & Genesect Ball Pickup Interaction Events            */
/* ------------------------------------------------------------------ */

struct PokebwLgInteractWork {
    void    *gameSystem;
    void    *fieldMap;
    void    *msgBg;
    void    *sysWin;
    void    *msgBuf;
    uint16_t heapId;
    uint16_t zoneId;
    uint16_t species;
    uint16_t post_script_id;
    uint8_t  level;
    uint8_t  kind;
    uint32_t pre_party_cnt;
    uint32_t pre_box_mask[LG_MAX_BOXES];
    int      paused;
    int      wait;
};

static int interact_api_ready(void)
{
    return (GAMESYSTEM_GetGameData != NULL &&
            GAME_DATA_GetMyParty != NULL &&
            GAME_DATA_GetMyItem != NULL &&
            GAME_EVENT_Create != NULL &&
            GAME_EVENT_GetWork != NULL &&
            GAME_EVENT_CallEvent != NULL &&
            GAME_DATA_GetLastBattleResult != NULL &&
            BTL_SETUP_Create != NULL &&
            STRBUF_Create != NULL &&
            STRBUF_Delete != NULL &&
            STRBUF_Clear != NULL &&
            STRBUF_AppendChar != NULL &&
            KEY_GetTrg != NULL &&
            GFL_USE_PlaySeDefaultVolume != NULL &&
            ov010_FLDMMDL_SysPauseMove != NULL &&
            ov010_FLDMMDL_SysResumeMove != NULL &&
            ov010_EVENT_BATTLE_CreateScriptedBattle != NULL &&
            ov021_FIELDMAP_GetZoneId != NULL &&
            ov021_FIELDMAP_GetMsgBg != NULL &&
            ov021_FIELDMAP_GetMmdlSys != NULL &&
            ov021_FIELDMAP_GetHeapId != NULL &&
            ov021_FIELDMAP_GetEncount != NULL &&
            ov021_FIELD_ENCOUNT_SetupParam != NULL &&
            ov021_FIELD_ENCOUNT_SetupWildBattle != NULL &&
            ov021_FIELD_MSGBG_CreateBottomSysWin != NULL &&
            ov021_FIELD_MSGBG_DeleteSysWin != NULL &&
            ov021_FIELD_MSGBG_ClearSysWin != NULL &&
            ov021_FIELD_MSGBG_SysWinPrintStr != NULL &&
            ov021_FIELD_MSGBG_SysWinMain != NULL &&
            ov021_FIELD_MSGBG_SysWinDrawCursor != NULL);
}

static uint32_t flag_for_kind(uint8_t kind)
{
    switch (kind) {
    case LG_KIND_KELDEO:   return LG_FLAG_KELDEO_CAUGHT;
    case LG_KIND_MELOETTA: return LG_FLAG_MELOETTA_CAUGHT;
    case LG_KIND_DRAGON:   return LG_FLAG_OPP_DRAGON_CAUGHT;
    default:               return LG_FLAG_GENESECT_CAUGHT;
    }
}

static int static_battle_event_main(void *event, int *seq, void *workPtr)
{
    struct PokebwLgInteractWork *w = (struct PokebwLgInteractWork *)workPtr;

    if (w == NULL) {
        return 1;
    }

    switch (*seq) {
    case 0: {
        void *mmdlSys = ov021_FIELDMAP_GetMmdlSys(w->fieldMap);
        const char *cry_msg;

        if (mmdlSys != NULL) {
            ov010_FLDMMDL_SysPauseMove(mmdlSys);
            w->paused = 1;
        }
        if (g_lg_mmdl != NULL && ov021_FIELDMAP_GetFieldPlayer != NULL &&
            ov021_FIELD_PLAYER_GetMmdl != NULL && ov010_FLDMMDL_GetDirDisp != NULL &&
            ov010_FLDMMDL_SetDirAll != NULL) {
            void *pl = ov021_FIELDMAP_GetFieldPlayer(w->fieldMap);
            void *pm = (pl != NULL) ? ov021_FIELD_PLAYER_GetMmdl(pl) : NULL;
            if (pm != NULL) {
                uint16_t pdir = ov010_FLDMMDL_GetDirDisp(pm);
                ov010_FLDMMDL_SetDirAll(g_lg_mmdl, (uint16_t)(pdir ^ 1u));
            }
        }
        if (PM_VOICE_Play != NULL) {
            (void)PM_VOICE_Play(w->species, 0u, 0u, 0u, 0u, 0u, 0u, NULL);
        }
        w->msgBg = ov021_FIELDMAP_GetMsgBg(w->fieldMap);
        w->msgBuf = (w->msgBg != NULL) ? STRBUF_Create(0x140u, w->heapId) : NULL;
        w->sysWin = (w->msgBg != NULL) ? ov021_FIELD_MSGBG_CreateBottomSysWin(w->msgBg, NULL) : NULL;
        if (w->msgBuf == NULL || w->sysWin == NULL) {
            *seq = 3;
            break;
        }
        if (w->kind == LG_KIND_KELDEO) {
            cry_msg = "Keldeo: Kyyyaaaooo!";
        } else if (w->kind == LG_KIND_MELOETTA) {
            cry_msg = "Meloetta hums a graceful melody!";
        } else if (w->species == LG_SPECIES_RESHIRAM) {
            cry_msg = "Reshiram: Gyaaaaooooh!!";
        } else {
            cry_msg = "Zekrom: Gyaaaaooooh!!";
        }
        lg_strbuf_set_ascii(w->msgBuf, cry_msg);
        ov021_FIELD_MSGBG_SysWinPrintStr(w->sysWin, 0u, 0u, w->msgBuf);
        *seq = 1;
        break;
    }
    case 1:
        if (ov021_FIELD_MSGBG_SysWinMain(w->sysWin) == 1u) {
            w->wait = 8;
            *seq = 2;
        }
        break;
    case 2: {
        int touch = (TOUCHPANEL_GetTrg != NULL && TOUCHPANEL_GetTrg() != 0);
        ov021_FIELD_MSGBG_SysWinDrawCursor(w->sysWin);
        if (w->wait > 0) {
            w->wait--;
        } else if ((KEY_GetTrg() & 0x0003u) != 0u || touch) {
            GFL_USE_PlaySeDefaultVolume(LG_SE_DECIDE);
            *seq = 3;
        }
        break;
    }
    case 3: {
        void *gd = GAMESYSTEM_GetGameData(w->gameSystem);
        void *enc = ov021_FIELDMAP_GetEncount(w->fieldMap);
        void *btlSetup;
        void *battleEv;
        struct LgEncountParam param;
        struct LgEncountMon mons[2];
        uint16_t weather = 0u;

        if (w->sysWin != NULL) {
            ov021_FIELD_MSGBG_DeleteSysWin(w->sysWin);
            w->sysWin = NULL;
        }
        if (w->msgBuf != NULL) {
            STRBUF_Delete(w->msgBuf);
            w->msgBuf = NULL;
        }
        if (w->paused && w->fieldMap != NULL) {
            void *mmdlSys = ov021_FIELDMAP_GetMmdlSys(w->fieldMap);
            if (mmdlSys != NULL) {
                ov010_FLDMMDL_SysResumeMove(mmdlSys);
            }
            w->paused = 0;
        }
        if (gd == NULL || enc == NULL) {
            *seq = 7;
            break;
        }

        snapshot_pre_catch_slots(gd, &w->pre_party_cnt, w->pre_box_mask);

        if (ov021_FIELDMAP_GetWeather != NULL && ov021_WEATHER_GetWeatherId != NULL) {
            void *wsys = ov021_FIELDMAP_GetWeather(w->fieldMap);
            if (wsys != NULL) {
                weather = ov021_WEATHER_GetWeatherId(wsys);
            }
        }
        memset(&param, 0, sizeof(param));
        ov021_FIELD_ENCOUNT_SetupParam(&param, gd, 0xFF, 0, weather);
        param.flags &= ~(1u << 5);
        param.monCount = 1u;

        memset(mons, 0, sizeof(mons));
        mons[0].species = w->species;
        mons[0].level = w->level;
        mons[0].form = 0u;
        mons[0].shinyMode = 0u; /* Honors Shiny Odds Multiplier */

        btlSetup = BTL_SETUP_Create(4u);
        if (btlSetup == NULL) {
            *seq = 7;
            break;
        }
        ov021_FIELD_ENCOUNT_SetupWildBattle(enc, &param, btlSetup, 4u, mons);
        battleEv = ov010_EVENT_BATTLE_CreateScriptedBattle(
            w->gameSystem, w->fieldMap, btlSetup, 0, 0);
        if (battleEv == NULL) {
            *seq = 7;
            break;
        }
        GAME_EVENT_CallEvent(event, battleEv);
        *seq = 4;
        break;
    }
    case 4: {
        void *gd = GAMESYSTEM_GetGameData(w->gameSystem);
        uint32_t res = (gd != NULL) ? GAME_DATA_GetLastBattleResult(gd) : 0u;
        void *fresh_fm = (GAMESYSTEM_GetFieldMap != NULL)
                             ? GAMESYSTEM_GetFieldMap(w->gameSystem)
                             : w->fieldMap;
        if (fresh_fm != NULL) {
            w->fieldMap = fresh_fm;
            w->msgBg = ov021_FIELDMAP_GetMsgBg(fresh_fm);
            w->heapId = ov021_FIELDMAP_GetHeapId(fresh_fm);
        }

        if (res != LG_BTL_RESULT_CAPTURE) {
            /* KO'd, fled, or whiteout: keep legendary in overworld until caught */
            *seq = 7;
            break;
        }

        {
            int in_party = 0;
            int stamped = apply_post_catch_stamp(
                gd, w->species, w->pre_party_cnt, w->pre_box_mask, &in_party);
            void *mmdlSys = (w->fieldMap != NULL) ? ov021_FIELDMAP_GetMmdlSys(w->fieldMap) : NULL;
            lg_flag_set(gd, flag_for_kind(w->kind));
            lg_despawn(mmdlSys);
            fprintf(stderr, "eidos: legendary: caught species=%u stamped=%d in_party=%d\n",
                    (unsigned)w->species, stamped, in_party);

            if ((w->kind == LG_KIND_KELDEO || w->kind == LG_KIND_MELOETTA) &&
                in_party) {
                uint16_t sid;
                void *target_npc = NULL;
                discover_zone_event_scripts(gd, w->zoneId);
                sid = (w->kind == LG_KIND_KELDEO)
                          ? g_keldeo_script_id
                          : g_meloetta_script_id;
                if (sid == 0u) {
                    sid = w->post_script_id;
                }
                if (sid != 0u) {
                    const struct LgMmdlHeader *nh = find_npc_header_by_script(gd, sid);
                    if (nh != NULL && mmdlSys != NULL && ov010_FLDMMDL_SysSearchObjId != NULL) {
                        target_npc = ov010_FLDMMDL_SysSearchObjId(mmdlSys, (uint32_t)nh->objId);
                    }
                    void *scene = __real_ov010_SCRIPT_SYS_CreateScriptEventSimple(
                        w->gameSystem, sid, target_npc, (int)w->heapId);
                    if (scene != NULL) {
                        GAME_EVENT_CallEvent(event, scene);
                        *seq = 7;
                        break;
                    }
                }
            } else if ((w->kind == LG_KIND_KELDEO || w->kind == LG_KIND_MELOETTA) &&
                       !in_party && w->msgBg != NULL) {
                const char *box_msg = (w->kind == LG_KIND_KELDEO)
                    ? "Keldeo was sent to your PC Box!\nBring it here with Cobalion,\nTerrakion & Virizion for Secret Sword."
                    : "Meloetta was sent to your PC Box!\nBring it back to Cafe Sonata\nin your party for Relic Song.";
                if (mmdlSys != NULL) {
                    ov010_FLDMMDL_SysPauseMove(mmdlSys);
                    w->paused = 1;
                }
                w->msgBuf = STRBUF_Create(0x140u, w->heapId);
                w->sysWin = ov021_FIELD_MSGBG_CreateBottomSysWin(w->msgBg, NULL);
                if (w->msgBuf != NULL && w->sysWin != NULL) {
                    lg_strbuf_set_ascii(w->msgBuf, box_msg);
                    ov021_FIELD_MSGBG_SysWinPrintStr(w->sysWin, 0u, 0u, w->msgBuf);
                    *seq = 5;
                    break;
                }
            }
        }
        *seq = 7;
        break;
    }
    case 5:
        if (ov021_FIELD_MSGBG_SysWinMain(w->sysWin) == 1u) {
            w->wait = 10;
            *seq = 6;
        }
        break;
    case 6: {
        int touch = (TOUCHPANEL_GetTrg != NULL && TOUCHPANEL_GetTrg() != 0);
        ov021_FIELD_MSGBG_SysWinDrawCursor(w->sysWin);
        if (w->wait > 0) {
            w->wait--;
        } else if ((KEY_GetTrg() & 0x0003u) != 0u || touch) {
            GFL_USE_PlaySeDefaultVolume(LG_SE_DECIDE);
            *seq = 7;
        }
        break;
    }
    case 7:
    default:
        if (w->sysWin != NULL) {
            ov021_FIELD_MSGBG_DeleteSysWin(w->sysWin);
            w->sysWin = NULL;
        }
        if (w->msgBuf != NULL) {
            STRBUF_Delete(w->msgBuf);
            w->msgBuf = NULL;
        }
        if (w->paused && w->fieldMap != NULL) {
            void *mmdlSys = ov021_FIELDMAP_GetMmdlSys(w->fieldMap);
            if (mmdlSys != NULL) {
                ov010_FLDMMDL_SysResumeMove(mmdlSys);
            }
            w->paused = 0;
        }
        return 1;
    }
    return 0;
}

static int genesect_ball_event_main(void *event, int *seq, void *workPtr)
{
    struct PokebwLgInteractWork *w = (struct PokebwLgInteractWork *)workPtr;
    (void)event;
    if (w == NULL) {
        return 1;
    }

    switch (*seq) {
    case 0: {
        static const uint16_t k_drives[4] = {
            LG_ITEM_DOUSE_DRIVE, LG_ITEM_SHOCK_DRIVE,
            LG_ITEM_BURN_DRIVE, LG_ITEM_CHILL_DRIVE
        };
        void *mmdlSys = ov021_FIELDMAP_GetMmdlSys(w->fieldMap);
        void *gd = GAMESYSTEM_GetGameData(w->gameSystem);
        void *party = (gd != NULL) ? GAME_DATA_GetMyParty(gd) : NULL;
        void *bag = (gd != NULL) ? GAME_DATA_GetMyItem(gd) : NULL;
        void *boxMgr = (gd != NULL && GAME_DATA_GetBoxManager != NULL) ? GAME_DATA_GetBoxManager(gd) : NULL;
        void *zukan = (gd != NULL && ZUKAN_SAVE_GetFromGameData != NULL) ? ZUKAN_SAVE_GetFromGameData(gd) : NULL;
        uint8_t card[LG_CARD_BYTES];
        void *mon = NULL;
        int added_to_party = 0, added_to_box = 0;
        size_t i;

        if (mmdlSys != NULL) {
            ov010_FLDMMDL_SysPauseMove(mmdlSys);
            w->paused = 1;
        }
        GFL_USE_PlaySeDefaultVolume(LG_SE_DECIDE);

        w->msgBg = ov021_FIELDMAP_GetMsgBg(w->fieldMap);
        w->msgBuf = (w->msgBg != NULL) ? STRBUF_Create(0x140u, w->heapId) : NULL;
        w->sysWin = (w->msgBg != NULL) ? ov021_FIELD_MSGBG_CreateBottomSysWin(w->msgBg, NULL) : NULL;
        if (w->msgBuf == NULL || w->sysWin == NULL) {
            *seq = 5;
            break;
        }

        if (gd != NULL && ov010_MYSTERY_GIFT_CreateMon != NULL) {
            pokebw_events_build_genesect_card(card);
            mon = ov010_MYSTERY_GIFT_CreateMon(card, (int)w->heapId, gd);
        }
        if (mon != NULL) {
            if (party != NULL && POKEPARTY_GetCount != NULL && POKEPARTY_Add != NULL &&
                POKEPARTY_GetCount(party) < 6u) {
                added_to_party = (POKEPARTY_Add(party, mon) != 0u);
            }
            if (!added_to_party && boxMgr != NULL && BOX_SAVEDATA_AddPokemon != NULL &&
                POKE_TOOL_CastToBoxParam != NULL) {
                added_to_box = (BOX_SAVEDATA_AddPokemon(boxMgr, POKE_TOOL_CastToBoxParam(mon)) != 0);
            }
            if ((added_to_party || added_to_box) && zukan != NULL && ZUKAN_SAVE_RegisterCaught != NULL) {
                ZUKAN_SAVE_RegisterCaught(zukan, mon);
            }
            if (GFL_HEAP_Free != NULL) {
                (void)GFL_HEAP_Free(mon);
            }
        }

        if (!added_to_party && !added_to_box) {
            lg_strbuf_set_ascii(w->msgBuf, "Your Party and PC Boxes are full!\nMake room and examine the ball again.");
            ov021_FIELD_MSGBG_SysWinPrintStr(w->sysWin, 0u, 0u, w->msgBuf);
            *seq = 3;
            break;
        }

        if (bag != NULL && MYITEM_SAVEDATA_GetItemQuantity != NULL &&
            MYITEM_SAVEDATA_CanAddItem != NULL && MYITEM_SAVEDATA_AddItem != NULL) {
            for (i = 0u; i < 4u; i++) {
                if (MYITEM_SAVEDATA_GetItemQuantity(bag, k_drives[i], w->heapId) == 0u &&
                    MYITEM_SAVEDATA_CanAddItem(bag, k_drives[i], 1u, w->heapId) != 0u) {
                    (void)MYITEM_SAVEDATA_AddItem(bag, k_drives[i], 1u, w->heapId);
                }
            }
        }

        lg_flag_set(gd, LG_FLAG_GENESECT_CAUGHT);
        lg_despawn(mmdlSys);

        lg_strbuf_set_ascii(
            w->msgBuf,
            added_to_party
                ? "You picked up the Scientist's\nPoke Ball! Obtained Genesect!"
                : "You picked up the Poke Ball!\nGenesect was sent to your PC Box!");
        ov021_FIELD_MSGBG_SysWinPrintStr(w->sysWin, 0u, 0u, w->msgBuf);
        *seq = 1;
        break;
    }
    case 1:
        if (ov021_FIELD_MSGBG_SysWinMain(w->sysWin) == 1u) {
            w->wait = 8;
            *seq = 2;
        }
        break;
    case 2: {
        int touch = (TOUCHPANEL_GetTrg != NULL && TOUCHPANEL_GetTrg() != 0);
        ov021_FIELD_MSGBG_SysWinDrawCursor(w->sysWin);
        if (w->wait > 0) {
            w->wait--;
        } else if ((KEY_GetTrg() & 0x0003u) != 0u || touch) {
            GFL_USE_PlaySeDefaultVolume(LG_SE_DECIDE);
            ov021_FIELD_MSGBG_ClearSysWin(w->sysWin);
            lg_strbuf_set_ascii(
                w->msgBuf,
                "You also recovered all 4 Drives:\nDouse, Shock, Burn & Chill Drive!");
            ov021_FIELD_MSGBG_SysWinPrintStr(w->sysWin, 0u, 0u, w->msgBuf);
            *seq = 3;
        }
        break;
    }
    case 3:
        if (ov021_FIELD_MSGBG_SysWinMain(w->sysWin) == 1u) {
            w->wait = 10;
            *seq = 4;
        }
        break;
    case 4: {
        int touch = (TOUCHPANEL_GetTrg != NULL && TOUCHPANEL_GetTrg() != 0);
        ov021_FIELD_MSGBG_SysWinDrawCursor(w->sysWin);
        if (w->wait > 0) {
            w->wait--;
        } else if ((KEY_GetTrg() & 0x0003u) != 0u || touch) {
            GFL_USE_PlaySeDefaultVolume(LG_SE_DECIDE);
            *seq = 5;
        }
        break;
    }
    case 5:
    default:
        if (w->sysWin != NULL) {
            ov021_FIELD_MSGBG_DeleteSysWin(w->sysWin);
            w->sysWin = NULL;
        }
        if (w->msgBuf != NULL) {
            STRBUF_Delete(w->msgBuf);
            w->msgBuf = NULL;
        }
        if (w->paused && w->fieldMap != NULL) {
            void *mmdlSys = ov021_FIELDMAP_GetMmdlSys(w->fieldMap);
            if (mmdlSys != NULL) {
                ov010_FLDMMDL_SysResumeMove(mmdlSys);
            }
            w->paused = 0;
        }
        return 1;
    }
    return 0;
}

static void dir_to_vec_lg(uint16_t dir, int32_t *vx, int32_t *vz)
{
    switch (dir) {
    case 0u: *vx = 0;  *vz = -1; break;
    case 1u: *vx = 0;  *vz = 1;  break;
    case 2u: *vx = -1; *vz = 0;  break;
    default: *vx = 1;  *vz = 0;  break;
    }
}

void *pokebw_legendary_check_interact(void *gameSystem, void *fieldMapArg)
{
    void *fm;
    void *gd;
    void *party;
    void *player;
    void *subscreen;
    struct LgVecFx32 ppos;
    uint16_t pdir;
    uint32_t trg;
    int32_t vx = 0, vz = 0;
    int64_t dx, dy, dz, fwd, lat;
    void *ev;
    struct PokebwLgInteractWork *w;

    if (g_pending_repair_script != 0u && gameSystem != NULL &&
        GAMESYSTEM_GetGameData != NULL && ov021_FIELDMAP_GetZoneId != NULL &&
        ov021_FIELDMAP_GetHeapId != NULL) {
        uint8_t kind = g_pending_repair_script;
        g_pending_repair_script = 0u;
        fm = (fieldMapArg != NULL)
                 ? fieldMapArg
                 : ((GAMESYSTEM_GetFieldMap != NULL) ? GAMESYSTEM_GetFieldMap(gameSystem) : NULL);
        gd = GAMESYSTEM_GetGameData(gameSystem);
        if (fm != NULL && gd != NULL) {
            uint16_t sid;
            discover_zone_event_scripts(gd, ov021_FIELDMAP_GetZoneId(fm));
            sid = (kind == LG_KIND_KELDEO) ? g_keldeo_script_id : g_meloetta_script_id;
            if (sid != 0u) {
                const struct LgMmdlHeader *nh = find_npc_header_by_script(gd, sid);
                void *mmdlSys = (ov021_FIELDMAP_GetMmdlSys != NULL) ? ov021_FIELDMAP_GetMmdlSys(fm) : NULL;
                void *target_npc = NULL;
                if (nh != NULL && mmdlSys != NULL && ov010_FLDMMDL_SysSearchObjId != NULL) {
                    target_npc = ov010_FLDMMDL_SysSearchObjId(mmdlSys, (uint32_t)nh->objId);
                }
                if (ov021_FIELDMAP_GetPlaceName != NULL && ov021_FIELD_PLACE_NAME_Cancel != NULL) {
                    void *placeName = ov021_FIELDMAP_GetPlaceName(fm);
                    if (placeName != NULL) {
                        (void)ov021_FIELD_PLACE_NAME_Cancel(placeName);
                    }
                }
                fprintf(stderr, "eidos: legendary: launching repaired script=%u for kind=%u\n",
                        (unsigned)sid, (unsigned)kind);
                return __real_ov010_SCRIPT_SYS_CreateScriptEventSimple(
                    gameSystem, sid, target_npc, (int)ov021_FIELDMAP_GetHeapId(fm));
            }
        }
    }

    if (g_lg_mmdl == NULL || g_lg_kind == 0u || gameSystem == NULL || !interact_api_ready()) {
        return NULL;
    }
    fm = (fieldMapArg != NULL) ? fieldMapArg : GAMESYSTEM_GetFieldMap(gameSystem);
    if (fm == NULL || ov021_FIELDMAP_GetZoneId(fm) != g_lg_zone) {
        return NULL;
    }
    if (ov021_FIELDMAP_GetSubscreen != NULL && ov021_FIELD_SUBSCREEN_GetMode != NULL) {
        subscreen = ov021_FIELDMAP_GetSubscreen(fm);
        if (subscreen != NULL && ov021_FIELD_SUBSCREEN_GetMode(subscreen) == 6u) {
            return NULL;
        }
    }
    trg = KEY_GetTrg();
    if ((trg & 1u) == 0u) {
        return NULL;
    }
    gd = GAMESYSTEM_GetGameData(gameSystem);
    player = ov021_FIELDMAP_GetFieldPlayer(fm);
    if (gd == NULL || player == NULL) {
        return NULL;
    }
    if (g_lg_kind != LG_KIND_GENESECT_BALL) {
        party = GAME_DATA_GetMyParty(gd);
        if (party == NULL || POKEPARTY_GetBattleReadyCount == NULL ||
            POKEPARTY_GetBattleReadyCount(party) == 0u) {
            return NULL;
        }
    }
    ov021_FIELD_PLAYER_GetPos(player, &ppos);
    pdir = ov021_FIELD_PLAYER_GetDirDisp(player);
    dir_to_vec_lg(pdir, &vx, &vz);

    dx = (int64_t)g_lg_pos.x - (int64_t)ppos.x;
    dy = (int64_t)g_lg_pos.y - (int64_t)ppos.y;
    dz = (int64_t)g_lg_pos.z - (int64_t)ppos.z;
    if (dy < 0) dy = -dy;
    if (dy > 0x18000) {
        return NULL;
    }
    fwd = dx * (int64_t)vx + dz * (int64_t)vz;
    lat = dx * (int64_t)vz - dz * (int64_t)vx;
    if (lat < 0) lat = -lat;
    if (fwd < 0x4000 || fwd > 0x1E000 || lat > 0xC000) {
        return NULL;
    }

    if (ov021_FIELDMAP_GetPlaceName != NULL && ov021_FIELD_PLACE_NAME_Cancel != NULL) {
        void *placeName = ov021_FIELDMAP_GetPlaceName(fm);
        if (placeName != NULL) {
            (void)ov021_FIELD_PLACE_NAME_Cancel(placeName);
        }
    }
    if (ov021_FIELD_PLAYER_ResetGridHold != NULL) {
        ov021_FIELD_PLAYER_ResetGridHold(player, 1);
    }
    if (ov021_FIELD_PLAYER_StopGridForcedMove != NULL) {
        ov021_FIELD_PLAYER_StopGridForcedMove(player);
    }
    if (ov021_FIELD_EVENT_CHECK_StopSoundAfterEvent != NULL) {
        ov021_FIELD_EVENT_CHECK_StopSoundAfterEvent(gameSystem, fm);
    }

    ev = GAME_EVENT_Create(
        gameSystem, NULL,
        (g_lg_kind == LG_KIND_GENESECT_BALL) ? genesect_ball_event_main : static_battle_event_main,
        (uint32_t)sizeof(struct PokebwLgInteractWork));
    if (ev != NULL) {
        w = (struct PokebwLgInteractWork *)GAME_EVENT_GetWork(ev);
        if (w != NULL) {
            w->gameSystem = gameSystem;
            w->fieldMap = fm;
            w->heapId = ov021_FIELDMAP_GetHeapId(fm);
            w->zoneId = g_lg_zone;
            w->species = g_lg_species;
            w->kind = g_lg_kind;
            w->post_script_id = (g_lg_kind == LG_KIND_KELDEO)
                                    ? g_keldeo_script_id
                                    : ((g_lg_kind == LG_KIND_MELOETTA) ? g_meloetta_script_id : 0u);
            w->level = (g_lg_kind == LG_KIND_KELDEO || g_lg_kind == LG_KIND_GENESECT_BALL) ? 15u : 50u;
        }
    }
    return ev;
}

/* ------------------------------------------------------------------ */
/* Trainer 526 (P2 Lab Plasma Scientist Dudley) Team Injection Wrapper */
/* ------------------------------------------------------------------ */

struct LgFieldEncount {
    void *fieldMap;
    void *gameSystem;
    void *gameData;
};

void __wrap_ov021_FIELD_ENCOUNT_SetupTrainerBattle(
    void *encount, void *btlSetup, uint32_t rule, uint32_t partnerId,
    uint32_t trainerId1, uint32_t trainerId2, uint16_t heapId)
{
    void *gd = NULL;

    __real_ov021_FIELD_ENCOUNT_SetupTrainerBattle(
        encount, btlSetup, rule, partnerId, trainerId1, trainerId2, heapId);

    if (trainerId1 != LG_TRAINER_DUDLEY || encount == NULL || btlSetup == NULL) {
        return;
    }
    gd = ((const struct LgFieldEncount *)encount)->gameData;
    if (!pokebw_legendary_should_trigger_genesect_scientist(gd)) {
        return;
    }
    if (BTL_SETUP_GetParty == NULL || POKEPARTY_GetCount == NULL ||
        POKEPARTY_Add == NULL || POKE_TOOL_Create == NULL ||
        POKE_TOOL_SetMoveSlot == NULL || POKE_TOOL_RecoverAllPP == NULL ||
        POKE_TOOL_RecalcParam == NULL || GFL_HEAP_Free == NULL) {
        return;
    }

    {
        static const uint16_t k_dudley_moves[4] = { 546u, 393u, 324u, 76u };
        void *enemy_party = BTL_SETUP_GetParty(btlSetup, 1);
        void *gen_mon;
        int i;

        if (enemy_party == NULL || POKEPARTY_GetCount(enemy_party) >= 6u) {
            return;
        }
        gen_mon = POKE_TOOL_Create(LG_SPECIES_GENESECT, 50u, 0x00002758ULL, heapId);
        if (gen_mon == NULL) {
            return;
        }
        for (i = 0; i < 4; i++) {
            POKE_TOOL_SetMoveSlot(gen_mon, k_dudley_moves[i], (uint32_t)i);
        }
        POKE_TOOL_RecoverAllPP(gen_mon);
        POKE_TOOL_RecalcParam(gen_mon);
        if (POKEPARTY_Add(enemy_party, gen_mon) != 0u) {
            g_dudley_battle_active = 1;
            fprintf(stderr, "eidos: legendary: injected Lv.50 Genesect onto Dudley (trainer 526)\n");
        }
        (void)GFL_HEAP_Free(gen_mon);
    }
}
