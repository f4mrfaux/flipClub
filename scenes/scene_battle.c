#include "../flipclub.h"

#include <furi.h>
#include <furi_hal_random.h>
#include <gui/view.h>
#include <input/input.h>
#include <dolphin/dolphin.h>

#define TAG "flipclub"

typedef enum {
    PhaseHandshake = 0, // sending HELLO, awaiting peer HELLO
    PhaseExchange,      // both HELLO done, sending READY, awaiting peer READY
    PhaseRound,         // collecting input, sending MOVE, awaiting peer MOVEs
    PhaseDone,          // result computed, showing outcome
    PhaseError,         // protocol abort
} BattlePhase;

#define BATTLE_RX_RING 4
typedef struct {
    FclbFrameHeader hdr;
    uint8_t         payload[FCLB_PAYLOAD_MAX];
    size_t          payload_len;
} RxSlot;

typedef struct {
    BattlePhase phase;
    uint8_t     round;
    uint32_t    our_nonce;
    uint32_t    peer_nonce;
    BattleInput inputs_self[FLIPCLUB_ROUNDS];
    BattleInput inputs_peer[FLIPCLUB_ROUNDS];
    bool        peer_move_present[FLIPCLUB_ROUNDS];
    BattleResult result;
    bool        won;
    char        status[48];

    // Worker -> GUI ring buffer; producer = on_link_rx_thunk (worker thread),
    // consumer = handle_rx (GUI thread). One custom event posted per write;
    // consumer drains everything available each time it runs.
    FuriMutex*  rx_mutex;
    RxSlot      rx_ring[BATTLE_RX_RING];
    uint8_t     rx_head; // producer
    uint8_t     rx_tail; // consumer

    FuriTimer*  round_timer;
    FuriTimer*  outcome_timer;
} BattleScene;

// File-scope pointer ONLY because the Sub-GHz worker callback runs on a
// non-GUI thread and has no way to reach scene state otherwise. Set on enter,
// cleared on exit, single in-flight battle by design (see net/link_subghz.h).
static BattleScene* g_scene = NULL;

#define INPUT_EVENT_BIT 0x200u
#define INPUT_EVENT_TIMEOUT_KEY 0xFFu

static BattleInput key_to_input(InputKey k) {
    switch(k) {
    case InputKeyOk:    return BattleInputAttack;
    case InputKeyLeft:  return BattleInputDodge;
    case InputKeyRight: return BattleInputTaunt;
    default:            return BattleInputNone;
    }
}

static void battle_draw(Canvas* canvas, void* model) {
    UNUSED(model);
    BattleScene* s = g_scene;
    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 12, "BATTLE");
    canvas_set_font(canvas, FontSecondary);
    if(!s) return;
    char buf[16];
    snprintf(buf, sizeof(buf), "R%u/%u", (unsigned)s->round + 1, (unsigned)FLIPCLUB_ROUNDS);
    canvas_draw_str(canvas, 90, 12, buf);
    canvas_draw_str_aligned(canvas, 64, 36, AlignCenter, AlignCenter, s->status);
}

static bool battle_input(InputEvent* event, void* context) {
    FlipClubApp* app = context;
    if(event->type != InputTypeShort) return false;
    if(event->key == InputKeyBack) {
        view_dispatcher_send_custom_event(app->view_dispatcher, FlipClubCustomEventBack);
        return true;
    }
    if(event->key == InputKeyOk || event->key == InputKeyLeft || event->key == InputKeyRight) {
        view_dispatcher_send_custom_event(
            app->view_dispatcher, INPUT_EVENT_BIT | (uint32_t)event->key);
        return true;
    }
    return false;
}

// Worker thread. Drain everything the link layer hands us into the ring buffer,
// then post a single custom event — handle_rx will consume all queued frames.
static void on_link_rx_thunk(
    const FclbFrameHeader* hdr, const uint8_t* payload, size_t payload_len, void* ctx) {
    FlipClubApp* app = ctx;
    BattleScene* s = g_scene;
    if(!s) return;
    furi_mutex_acquire(s->rx_mutex, FuriWaitForever);
    uint8_t next_head = (s->rx_head + 1) % BATTLE_RX_RING;
    if(next_head == s->rx_tail) {
        // Ring full — overwrite oldest by advancing tail. Better to lose the
        // oldest (likely already stale) than silently drop the newest.
        s->rx_tail = (s->rx_tail + 1) % BATTLE_RX_RING;
    }
    RxSlot* slot = &s->rx_ring[s->rx_head];
    slot->hdr = *hdr;
    slot->payload_len =
        payload_len < sizeof(slot->payload) ? payload_len : sizeof(slot->payload);
    memcpy(slot->payload, payload, slot->payload_len);
    s->rx_head = next_head;
    furi_mutex_release(s->rx_mutex);
    view_dispatcher_send_custom_event(app->view_dispatcher, FlipClubCustomEventLinkRx);
}

static void round_timer_cb(void* ctx) {
    FlipClubApp* app = ctx;
    view_dispatcher_send_custom_event(
        app->view_dispatcher, INPUT_EVENT_BIT | INPUT_EVENT_TIMEOUT_KEY);
}

static void outcome_timer_cb(void* ctx) {
    FlipClubApp* app = ctx;
    view_dispatcher_send_custom_event(app->view_dispatcher, FlipClubCustomEventBattleDone);
}

static void send_hello(FlipClubApp* app, BattleScene* s) {
    FclbHelloPayload h = {0};
    h.nonce = s->our_nonce;
    uint32_t hash = fclb_fnv1a((const uint8_t*)&app->local_snapshot, sizeof(PetSnapshot));
    memcpy(h.snapshot_hash, &hash, 4);
    link_subghz_send(app->link, FclbOpHello, 0, 0, &h, sizeof(h));
}

static void send_ready(FlipClubApp* app) {
    FclbReadyPayload r;
    r.snapshot = app->local_snapshot;
    link_subghz_send(app->link, FclbOpReady, 0, 0, &r, sizeof(r));
}

static void send_move(FlipClubApp* app, BattleScene* s) {
    FclbMovePayload m = {0};
    m.round = s->round;
    m.input_choice = (uint8_t)s->inputs_self[s->round];
    link_subghz_send(app->link, FclbOpMove, s->round, 0, &m, sizeof(m));
}

static void start_round_window(BattleScene* s) {
    // inputs_self[round] is already initialized to BattleInputNone in on_enter;
    // remains None on timeout.
    snprintf(s->status, sizeof(s->status), "R%u: A=hit L=dodge R=taunt",
             (unsigned)s->round + 1);
    furi_timer_start(s->round_timer, furi_ms_to_ticks(700));
}

static void resolve_if_complete(FlipClubApp* app, BattleScene* s) {
    // Idempotency: don't re-resolve once we've already finished. Without this
    // a duplicate MOVE frame would award dolphin XP twice and double-count W/L.
    if(s->phase == PhaseDone || s->phase == PhaseError) return;

    for(int i = 0; i < FLIPCLUB_ROUNDS; i++) {
        if(!s->peer_move_present[i]) return;
    }
    uint32_t seed = battle_engine_combine_seed(s->our_nonce, s->peer_nonce);
    battle_engine_resolve(
        &app->local_snapshot, &app->peer_snapshot, seed,
        s->inputs_self, s->inputs_peer, &s->result);
    s->won = s->result.a_wins;
    app->last_battle = s->result;

    if(s->result.draw)        snprintf(s->status, sizeof(s->status), "DRAW");
    else if(s->won)           snprintf(s->status, sizeof(s->status), "VICTORY");
    else                      snprintf(s->status, sizeof(s->status), "DEFEAT");

    pet_save_record_battle(&app->save, s->won && !s->result.draw);
    pet_save_store(&app->save);
    if(s->won && !s->result.draw) {
        dolphin_deed(DolphinDeedPluginGameWin);
    }
    s->phase = PhaseDone;
    furi_timer_start(s->outcome_timer, furi_ms_to_ticks(3000));
}

static void process_frame(FlipClubApp* app, BattleScene* s, RxSlot* slot) {
    switch(slot->hdr.opcode) {
    case FclbOpHello:
        if(slot->payload_len >= sizeof(FclbHelloPayload)) {
            FclbHelloPayload h; memcpy(&h, slot->payload, sizeof(h));
            s->peer_nonce = h.nonce;
            if(s->phase == PhaseHandshake) {
                send_ready(app);
                s->phase = PhaseExchange;
                snprintf(s->status, sizeof(s->status), "Exchanging stats...");
            }
        }
        break;
    case FclbOpReady:
        if(slot->payload_len >= sizeof(FclbReadyPayload)) {
            FclbReadyPayload r; memcpy(&r, slot->payload, sizeof(r));
            app->peer_snapshot = r.snapshot;
            if(s->phase == PhaseExchange) {
                s->phase = PhaseRound;
                s->round = 0;
                start_round_window(s);
            }
        }
        break;
    case FclbOpMove:
        if(slot->payload_len >= sizeof(FclbMovePayload)) {
            FclbMovePayload m; memcpy(&m, slot->payload, sizeof(m));
            // Drop MOVEs that arrive before READY exchange — peer_snapshot
            // would still be zero-init, resolve would run on garbage stats.
            if(s->phase < PhaseRound) break;
            if(m.round >= FLIPCLUB_ROUNDS) break;
            BattleInput choice = (m.input_choice <= (uint8_t)BattleInputNone)
                ? (BattleInput)m.input_choice
                : BattleInputNone;
            s->inputs_peer[m.round] = choice;
            s->peer_move_present[m.round] = true;
            resolve_if_complete(app, s);
        }
        break;
    case FclbOpBye:
        s->phase = PhaseError;
        snprintf(s->status, sizeof(s->status), "Peer left");
        furi_timer_start(s->outcome_timer, furi_ms_to_ticks(1500));
        break;
    default: break;
    }
}

static void handle_rx(FlipClubApp* app, BattleScene* s) {
    while(1) {
        RxSlot local;
        furi_mutex_acquire(s->rx_mutex, FuriWaitForever);
        if(s->rx_head == s->rx_tail) {
            furi_mutex_release(s->rx_mutex);
            return;
        }
        local = s->rx_ring[s->rx_tail];
        s->rx_tail = (s->rx_tail + 1) % BATTLE_RX_RING;
        furi_mutex_release(s->rx_mutex);
        process_frame(app, s, &local);
    }
}

void scene_battle_on_enter(void* context) {
    FlipClubApp* app = context;
    BattleScene* s = malloc(sizeof(BattleScene));
    if(!s) furi_crash("flipclub: OOM on battle scene");
    memset(s, 0, sizeof(*s));
    // BattleInputNone is the "missed" sentinel (3); zero would map to
    // BattleInputAttack (0) and silently bias aborted rounds toward Attack.
    for(int i = 0; i < FLIPCLUB_ROUNDS; i++) {
        s->inputs_self[i] = BattleInputNone;
        s->inputs_peer[i] = BattleInputNone;
    }
    s->phase = PhaseHandshake;
    s->our_nonce = furi_hal_random_get();
    s->rx_mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    s->round_timer   = furi_timer_alloc(round_timer_cb, FuriTimerTypeOnce, app);
    s->outcome_timer = furi_timer_alloc(outcome_timer_cb, FuriTimerTypeOnce, app);
    snprintf(s->status, sizeof(s->status), "Linking...");
    g_scene = s;

    pet_snapshot_build(&app->local_snapshot, &app->save);

    view_set_draw_callback(app->battle_view, battle_draw);
    view_set_input_callback(app->battle_view, battle_input);
    view_set_context(app->battle_view, app);
    view_dispatcher_switch_to_view(app->view_dispatcher, FlipClubViewBattle);

    if(!link_subghz_start(app->link, app->pair_result.frequency_hz, app->pair_result.session_id)) {
        s->phase = PhaseError;
        snprintf(s->status, sizeof(s->status), "Sub-GHz blocked here");
        furi_timer_start(s->outcome_timer, furi_ms_to_ticks(2000));
        return;
    }
    // Send HELLO BEFORE registering the RX callback. Otherwise a peer HELLO
    // could land before ours is sent, handle_rx would respond with READY, and
    // the peer would have a zero our_nonce → divergent battle seed.
    send_hello(app, s);
    link_subghz_set_rx_callback(app->link, on_link_rx_thunk, app);
}

bool scene_battle_on_event(void* context, SceneManagerEvent event) {
    FlipClubApp* app = context;
    BattleScene* s = g_scene;
    if(!s) return false;

    if(event.type == SceneManagerEventTypeBack) {
        scene_manager_search_and_switch_to_previous_scene(
            app->scene_manager, FlipClubSceneMainMenu);
        return true;
    }
    if(event.type != SceneManagerEventTypeCustom) return false;

    if(event.event == FlipClubCustomEventLinkRx) { handle_rx(app, s); return true; }
    if(event.event == FlipClubCustomEventBattleDone || event.event == FlipClubCustomEventBack) {
        scene_manager_search_and_switch_to_previous_scene(
            app->scene_manager, FlipClubSceneMainMenu);
        return true;
    }
    if((event.event & 0xFF00u) == INPUT_EVENT_BIT) {
        if(s->phase != PhaseRound) return true;
        uint8_t k = event.event & 0xFFu;
        BattleInput choice =
            (k == INPUT_EVENT_TIMEOUT_KEY) ? BattleInputNone : key_to_input((InputKey)k);
        // First press wins; ignore extra mashes within the window.
        if(s->inputs_self[s->round] != BattleInputNone && choice != BattleInputNone) return true;
        s->inputs_self[s->round] = choice;
        furi_timer_stop(s->round_timer);
        send_move(app, s);
        if(s->round + 1 < FLIPCLUB_ROUNDS) {
            s->round++;
            start_round_window(s);
        } else {
            snprintf(s->status, sizeof(s->status), "Awaiting peer...");
            // If peer's last MOVE arrived first we're already resolvable; the
            // RX path can't fire it because peer_move_present check needs ALL
            // 4 rounds, and the LAST peer MOVE may have arrived before our
            // last input. Try here too.
            resolve_if_complete(app, s);
        }
        return true;
    }
    return false;
}

void scene_battle_on_exit(void* context) {
    FlipClubApp* app = context;
    BattleScene* s = g_scene;

    // Tear-down order matters — the worker callback and timer callbacks all
    // dereference g_scene + s->rx_mutex. Stop everything that can fire FIRST,
    // THEN clear g_scene, THEN free.
    link_subghz_set_rx_callback(app->link, NULL, NULL);
    link_subghz_stop(app->link);
    if(s) {
        furi_timer_stop(s->round_timer);
        furi_timer_stop(s->outcome_timer);
    }
    g_scene = NULL;

    view_set_draw_callback(app->battle_view, NULL);
    view_set_input_callback(app->battle_view, NULL);
    if(s) {
        furi_timer_free(s->round_timer);
        furi_timer_free(s->outcome_timer);
        furi_mutex_free(s->rx_mutex);
        free(s);
    }
}
