/* System functions Ys Seven needs and the recomp's runtime does not have. Included into hle.c (patches/patch_rt.py),
 * so it can use its file, pad and scheduler helpers. Behaviour and error codes as in PPSSPP (sceKernelMbx, sceKernelMutex). */

/* mailboxes: the messages are linked through their own first word, as the PSP's kernel does it */
typedef struct { int used; uint32_t uid, attr, head, tail; int n; } Mbx;
static Mbx s_mbx[64];
static Mbx *mbx_find(uint32_t uid) { for (int i = 0; i < 64; i++) if (s_mbx[i].used && s_mbx[i].uid == uid) return &s_mbx[i]; return NULL; }
/* YS7_MBXLOG=1: every message sent and received, with its first words */
static void mbx_log(CpuState *s, const char *w, uint32_t uid, uint32_t p) { static int on = -1; if (on < 0) on = getenv("YS7_MBXLOG") != NULL; if (!on) return;
    fprintf(stderr, "mbx %x %s msg %08x thr %x ra %08x:", uid, w, p, sched_current_uid(), s->r[31]); for (uint32_t i = 0; i < 48; i += 4) fprintf(stderr, " %08x", MEM_R32(p + i)); fputc('\n', stderr); }
static uint32_t y_CreateMbx(CpuState *s) {
    for (int i = 0; i < 64; i++) if (!s_mbx[i].used) { s_mbx[i] = (Mbx){ 1, sr_alloc_uid(), A1, 0, 0, 0 }; return s_mbx[i].uid; }
    return 0x80020190u; }
static uint32_t y_DeleteMbx(CpuState *s) { Mbx *m = mbx_find(A0); if (!m) return 0x8002019Bu; m->used = 0; sched_wake(A0); return 0; }
static uint32_t y_SendMbx(CpuState *s) {
    Mbx *m = mbx_find(A0); const uint32_t p = A1; if (!m) return 0x8002019Bu; mbx_log(s, "send", A0, p);
    if (!m->n) { m->head = m->tail = p; MEM_W32(p, p); }
    else if (m->attr & 0x400) {                      /* by message priority, a low number first */
        uint32_t prev = m->tail, cur = m->head; int i = 0;
        while (i < m->n && MEM_R8(cur + 4) <= MEM_R8(p + 4)) { prev = cur; cur = MEM_R32(cur); i++; }
        MEM_W32(p, cur); MEM_W32(prev, p); if (i == 0) m->head = p; if (i == m->n) m->tail = p; }
    else { MEM_W32(p, m->head); MEM_W32(m->tail, p); m->tail = p; }
    m->n++; sched_wake(m->uid); sched_preempt(); return 0; }
static void mbx_take(Mbx *m, uint32_t out) {
    const uint32_t p = m->head; m->head = MEM_R32(p); if (--m->n) MEM_W32(m->tail, m->head); else m->head = m->tail = 0;
    MEM_W32(p, 0); MEM_W32(out, p); }
static uint32_t y_ReceiveMbx(CpuState *s) {
    const uint32_t uid = A0, out = A1, to = A2; Mbx *m = mbx_find(uid);
    { static int n; if (getenv("YS7_MBXLOG") && n++ < 12) fprintf(stderr, "mbx %x receive: %s, %d waiting, timeout %u us\n", uid, m ? "ok" : "no such mailbox", m ? m->n : 0, to ? MEM_R32(to) : 0); }
    if (!m) return 0x8002019Bu;
    while (!m->n) { if (to) { if (sched_block_on_timeout(uid, MEM_R32(to))) return 0x800201A8u; } else sched_block_on(uid);
        if (!(m = mbx_find(uid))) return 0x800201B5u; }
    mbx_take(m, out); mbx_log(s, "recv", uid, MEM_R32(out)); return 0; }
static uint32_t y_PollMbx(CpuState *s) { Mbx *m = mbx_find(A0); if (!m) return 0x8002019Bu; if (!m->n) return 0x800201B2u; mbx_take(m, A1); mbx_log(s, "poll", A0, MEM_R32(A1)); return 0; }

typedef struct { int used; uint32_t uid, attr, owner; int n; } Mtx;
static Mtx s_mtx[64];
static Mtx *mtx_find(uint32_t uid) { for (int i = 0; i < 64; i++) if (s_mtx[i].used && s_mtx[i].uid == uid) return &s_mtx[i]; return NULL; }
static uint32_t y_CreateMutex(CpuState *s) {
    if ((int)A2 < 0 || ((int)A2 > 1 && !(A1 & 0x200))) return 0x800201BDu;
    for (int i = 0; i < 64; i++) if (!s_mtx[i].used) { s_mtx[i] = (Mtx){ 1, sr_alloc_uid(), A1, A2 ? sched_current_uid() : 0, (int)A2 }; return s_mtx[i].uid; }
    return 0x80020190u; }
static uint32_t y_DeleteMutex(CpuState *s) { Mtx *m = mtx_find(A0); if (!m) return 0x800201C3u; m->used = 0; sched_wake(A0); return 0; }
static uint32_t y_LockMutex(CpuState *s) {
    const uint32_t uid = A0, to = A2, me = sched_current_uid(); const int c = (int)A1; Mtx *m = mtx_find(uid); if (!m) return 0x800201C3u;
    if (c <= 0 || (c > 1 && !(m->attr & 0x200))) return 0x800201BDu;
    if (m->n && m->owner == me && !(m->attr & 0x200)) return 0x800201C8u;
    while (m->n && m->owner != me) { if (to) { if (sched_block_on_timeout(uid, MEM_R32(to))) return 0x800201A8u; } else sched_block_on(uid);
        if (!(m = mtx_find(uid))) return 0x800201B5u; }
    m->owner = me; m->n += c; return 0; }
static uint32_t y_UnlockMutex(CpuState *s) {
    Mtx *m = mtx_find(A0); const int c = (int)A1; if (!m) return 0x800201C3u; if (c <= 0) return 0x800201BDu;
    if (!m->n || m->owner != sched_current_uid()) return 0x800201C5u; if (c > m->n) return 0x800201C7u;
    if (!(m->n -= c)) { m->owner = 0; sched_wake(A0); sched_preempt(); } return 0; }

static uint32_t y_WaitVblankMulti(CpuState *s) { for (int n = (int)A0; n > 0; n--) sched_wait_vblank(); return 0; }
static uint32_t y_CtrlPeek(CpuState *s) { return ctrl_fill_n(A0, A1, 0, 1); }
static uint32_t y_IoWriteAsync(CpuState *s) { const uint32_t fd = A0, n = h_IoWrite(s); if (fd < 64 && s_fds[fd].used) s_fds[fd].async_res = (int64_t)(int32_t)n; return 0; }
/* the runtime took this for the 32-bit call: its offset is 64 bits (a2:a3), whence comes after it */
static uint32_t y_IoLseekAsync(CpuState *s) { const uint32_t fd = A0; const uint32_t lo = h_IoLseek(s); const uint32_t hi = s->r[3];
    if (fd < 64 && s_fds[fd].used) s_fds[fd].async_res = (int64_t)((uint64_t)hi << 32 | lo); return 0; }
static uint32_t y_IoIoctlAsync(CpuState *s) { const uint32_t fd = A0; HleEntry *e = hle_find(0x63632449u); const uint32_t r = e ? e->fn(s) : 0;
    if (fd < 64 && s_fds[fd].used) s_fds[fd].async_res = (int64_t)(int32_t)r; return 0; }
/* vblank handlers: up to 32 of them, each called with (its number, its argument); the runtime kept one and gave it the argument first */
static struct { uint32_t h, arg; int on; } s_vbl[32];
static uint32_t y_RegisterSubIntr(CpuState *s) { if (A0 != 30) return 0; if (A1 >= 32) return 0x80020066u; if (s_vbl[A1].h) return 0x80020067u; s_vbl[A1].h = A2; s_vbl[A1].arg = A3; s_vbl[A1].on = 0; return 0; }
static uint32_t y_ReleaseSubIntr(CpuState *s) { if (A0 != 30) return 0; if (A1 >= 32) return 0x80020066u; if (!s_vbl[A1].h) return 0x80020068u; s_vbl[A1].h = 0; s_vbl[A1].on = 0; return 0; }
static uint32_t y_EnableSubIntr(CpuState *s) { if (A0 == 30 && A1 < 32) s_vbl[A1].on = 1; return 0; }
static uint32_t y_DisableSubIntr(CpuState *s) { if (A0 == 30 && A1 < 32) s_vbl[A1].on = 0; return 0; }
uint32_t ys7_vbl_handler(int i, uint32_t *arg) { *arg = s_vbl[i].arg; return s_vbl[i].on ? s_vbl[i].h : 0; }
static void ys7_register_late(void) {    /* these replace the runtime's own */
    sr_hle_register(0x71b19e77, "sceIoLseekAsync", y_IoLseekAsync);
    sr_hle_register(0xca04a2b9, "sceKernelRegisterSubIntrHandler", y_RegisterSubIntr); sr_hle_register(0xd61e6961, "sceKernelReleaseSubIntrHandler", y_ReleaseSubIntr);
    sr_hle_register(0xfb8e22ec, "sceKernelEnableSubIntr", y_EnableSubIntr); sr_hle_register(0x8a389411, "sceKernelDisableSubIntr", y_DisableSubIntr); }
/* what the last decoded picture was: shown (1), its size; the game reads it after sceMpegAvcDecode */
static uint32_t y_AvcDecodeDetail(CpuState *s) { const uint32_t d = A1; for (uint32_t i = 0; i < 52; i += 4) MEM_W32(d + i, 0); MEM_W32(d + 8, 480); MEM_W32(d + 12, 272); MEM_W32(d + 32, 1); return 0; }

static void ys7_register(void) {
    sr_hle_register(0x8125221d, "sceKernelCreateMbx", y_CreateMbx); sr_hle_register(0x86255ada, "sceKernelDeleteMbx", y_DeleteMbx);
    sr_hle_register(0xe9b3061e, "sceKernelSendMbx", y_SendMbx); sr_hle_register(0x18260574, "sceKernelReceiveMbx", y_ReceiveMbx);
    sr_hle_register(0x0d81716a, "sceKernelPollMbx", y_PollMbx);
    sr_hle_register(0xb7d098c6, "sceKernelCreateMutex", y_CreateMutex); sr_hle_register(0xf8170fbe, "sceKernelDeleteMutex", y_DeleteMutex);
    sr_hle_register(0xb011b11f, "sceKernelLockMutex", y_LockMutex); sr_hle_register(0x6b30100f, "sceKernelUnlockMutex", y_UnlockMutex);
    sr_hle_register(0x40f1469c, "sceDisplayWaitVblankStartMulti", y_WaitVblankMulti);
    sr_hle_register(0x3a622550, "sceCtrlPeekBufferPositive", y_CtrlPeek);
    sr_hle_register(0x3b84732d, "sceKernelCpuResumeIntrWithSync", h_ok);
    sr_hle_register(0xea748e31, "sceKernelChangeCurrentThreadAttr", h_ok);
    sr_hle_register(0x35669d4c, "sceKernelSetCompiledSdkVersion600_602", h_SetCompiledSdkVersion);
    sr_hle_register(0xebd177d6, "scePowerSetClockFrequency350", h_ok); sr_hle_register(0x843fbf43, "scePowerSetCpuClockFrequency", h_ok);
    sr_hle_register(0x37fb5c42, "sceKernelGetGPI", h_ok);
    sr_hle_register(0x0facab19, "sceIoWriteAsync", y_IoWriteAsync); sr_hle_register(0xab96437f, "sceIoSync", h_ok);
    sr_hle_register(0xe95a012b, "sceIoIoctlAsync", y_IoIoctlAsync);
    sr_hle_register(0x0f6c18d7, "sceMpegAvcDecodeDetail", y_AvcDecodeDetail); }
