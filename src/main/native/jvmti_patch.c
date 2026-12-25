/*
 * jvmti_patch.c - JVMTI class-file hooks for GTOCore 0.6.0-dev38
 * (gtocore 26.12.11, gtceu 26.12.10).
 *
 * GTOCore's release jar renames its internal machine classes and methods to
 * protected Unicode names. The classes below were identified in the shipped
 * jar by their constant pools and bytecode and are pinned to this exact build.
 *
 * Generic rule (all targets):
 *   Every `invokevirtual RecipeBuilder.duration(int)` whose argument is a
 *   compile-time push (bipush/sipush) gets that immediate divided by the
 *   configured divisor: new = max(1, old / divisor). Only the duration operand
 *   is touched; unrelated literals such as coolant amounts or tick intervals
 *   in the same class stay intact.
 *
 * Special cases:
 *   Slaughterhouse: duration = max(60, 600 - attackDamage). The whole
 *     expression is rewritten in place to max(max(1,60/div), (600-d)/div).
 *   AdvancedInfiniteDrillLogic: getOutputPerSecond()'s idle fallback computes
 *     `amount * 20 / MAX_PROGRESS`; at divisor 20 the divisor constant is
 *     rewritten to a long 1 so the displayed rate matches the accelerated
 *     recipe. The working path already divides by the live recipe.duration.
 */

#include <jvmti.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>

typedef unsigned char  ju1;
typedef unsigned short ju2;
typedef unsigned int   ju4;

static jvmtiEnv* g_jvmti = NULL;
static int g_jvmti_ready = 0;
static FILE* jvmti_lf = NULL;
static int g_divisor = 20;

static void jvmti_log(const char* fmt, ...) {
    char buf[1024];
    va_list a;
    va_start(a, fmt);
    vsnprintf(buf, sizeof(buf), fmt, a);
    va_end(a);
    printf("[JVMTI] %s\n", buf);
    if (!jvmti_lf) jvmti_lf = fopen("gtocutcorners_jvmti.log", "a");
    if (jvmti_lf) { fprintf(jvmti_lf, "[JVMTI] %s\n", buf); fflush(jvmti_lf); }
}

static ju2 rd_u2(const ju1* p) { return (ju2) (((ju2) p[0] << 8) | p[1]); }
static ju4 rd_u4(const ju1* p) { return ((ju4) p[0] << 24) | ((ju4) p[1] << 16) | ((ju4) p[2] << 8) | p[3]; }
static void wr_u2(ju1* p, ju2 v) { p[0] = (ju1) (v >> 8); p[1] = (ju1) v; }
static void wr_u4(ju1* p, ju4 v) { p[0] = (ju1) (v >> 24); p[1] = (ju1) (v >> 16); p[2] = (ju1) (v >> 8); p[3] = (ju1) v; }

/* length of the operand bytes following opcode `op` (0 for no-operand ops) */
static int op_operand_len(ju1 op, const ju1* code, int code_len, int pos) {
    switch (op) {
    case 0xaa: {
        int pad = (4 - ((pos + 1) % 4)) % 4;
        const ju1* p = code + pos + 1 + pad;
        if (pos + 1 + pad + 12 > code_len) return -1;
        int low = (int) rd_u4(p + 4), high = (int) rd_u4(p + 8);
        return pad + 12 + (high - low + 1) * 4;
    }
    case 0xab: {
        int pad = (4 - ((pos + 1) % 4)) % 4;
        const ju1* p = code + pos + 1 + pad;
        if (pos + 1 + pad + 8 > code_len) return -1;
        int npairs = (int) rd_u4(p + 4);
        return pad + 8 + npairs * 8;
    }
    case 0xc4:
        if (pos + 1 >= code_len) return -1;
        return code[pos + 1] == 0x84 ? 5 : 3;
    case 0x10: case 0x12: case 0xbc: case 0xa9:
    case 0x15: case 0x16: case 0x17: case 0x18: case 0x19:
    case 0x36: case 0x37: case 0x38: case 0x39: case 0x3a:
        return 1;
    case 0x11: case 0x13: case 0x14: case 0x84:
    case 0x99: case 0x9a: case 0x9b: case 0x9c: case 0x9d: case 0x9e:
    case 0x9f: case 0xa0: case 0xa1: case 0xa2: case 0xa3: case 0xa4:
    case 0xa5: case 0xa6: case 0xa7: case 0xa8:
    case 0xb2: case 0xb3: case 0xb4: case 0xb5: case 0xb6: case 0xb7: case 0xb8:
    case 0xbb: case 0xbd: case 0xc0: case 0xc1: case 0xc6: case 0xc7:
        return 2;
    case 0xc5:
        return 3;
    case 0xc8: case 0xc9: case 0xb9: case 0xba:
        return 4;
    default:
        return 0;
    }
}

/* ======================== constant pool helpers ======================== */

static ju1 cp_tag_at(const ju1* data, jint len, ju2 idx, int* outOff) {
    ju2 cc = rd_u2(data + 8);
    if (idx == 0 || idx >= cc) return 0;
    int o = 10;
    for (ju2 i = 1; i < idx; i++) {
        if (o >= len) return 0;
        ju1 t = data[o];
        o++;
        switch (t) {
        case 1: { if (o + 2 > len) return 0; ju2 sl = rd_u2(data + o); o += 2 + sl; break; }
        case 3: case 4: o += 4; break;
        case 5: case 6: o += 8; i++; break;
        case 7: case 8: case 16: case 19: case 20: o += 2; break;
        case 9: case 10: case 11: case 12: case 17: case 18: o += 4; break;
        case 15: o += 3; break;
        default: return 0;
        }
    }
    if (o >= len) return 0;
    *outOff = o;
    return data[o];
}

static int cp_utf8_copy(const ju1* data, jint len, ju2 idx, char* buf, int bsz) {
    int o;
    if (cp_tag_at(data, len, idx, &o) != 1) return -1;
    ju2 sl = rd_u2(data + o + 1);
    if (o + 3 + sl > len || sl >= bsz) return -1;
    memcpy(buf, data + o + 3, sl);
    buf[sl] = 0;
    return 0;
}

static int cp_methodref_matches(const ju1* data, jint len, ju2 idx,
                                const char* owner, const char* name, const char* desc) {
    int o, co, no;
    char cn[512], fn[256], fd[256];
    if (cp_tag_at(data, len, idx, &o) != 10) return 0;
    ju2 ci = rd_u2(data + o + 1), nti = rd_u2(data + o + 3);
    if (cp_tag_at(data, len, ci, &co) != 7) return 0;
    if (cp_utf8_copy(data, len, rd_u2(data + co + 1), cn, sizeof(cn)) != 0) return 0;
    if (strcmp(cn, owner) != 0) return 0;
    if (cp_tag_at(data, len, nti, &no) != 12) return 0;
    if (cp_utf8_copy(data, len, rd_u2(data + no + 1), fn, sizeof(fn)) != 0) return 0;
    if (cp_utf8_copy(data, len, rd_u2(data + no + 3), fd, sizeof(fd)) != 0) return 0;
    return strcmp(fn, name) == 0 && strcmp(fd, desc) == 0;
}

static int cp_long_is(const ju1* data, jint len, ju2 idx, ju4 expect) {
    int o;
    if (cp_tag_at(data, len, idx, &o) != 5) return 0;
    if (o + 9 > len) return 0;
    ju4 hi = rd_u4(data + o + 1), lo = rd_u4(data + o + 5);
    return hi == 0 && lo == expect;
}

/* ======================== class file parser ======================== */

typedef int (*code_fn)(ju1* code, int code_len, const ju1* cls, jint cls_len,
                       const char* mname, const char* mdesc, void* user);

static int skip_members(const ju1* d, jint len, int o, int count) {
    for (int m = 0; m < count; m++) {
        if (o + 8 > len) return -1;
        ju2 ac = rd_u2(d + o + 6);
        o += 8;
        for (ju2 a = 0; a < ac; a++) {
            if (o + 6 > len) return -1;
            ju4 al = rd_u4(d + o + 2);
            o += 6 + (int) al;
            if (o > len) return -1;
        }
    }
    return o;
}

/* Calls cb for every Code attribute of every method. Returns number of code blocks visited or -1. */
static int for_each_code(ju1* d, jint len, code_fn cb, void* user) {
    if (len < 10 || rd_u4(d) != 0xCAFEBABEu) return -1;
    ju2 cc = rd_u2(d + 8);
    int o = 10;
    for (ju2 i = 1; i < cc; i++) {
        if (o >= len) return -1;
        ju1 t = d[o];
        o++;
        switch (t) {
        case 1: { if (o + 2 > len) return -1; ju2 sl = rd_u2(d + o); o += 2 + sl; break; }
        case 3: case 4: o += 4; break;
        case 5: case 6: o += 8; i++; break;
        case 7: case 8: case 16: case 19: case 20: o += 2; break;
        case 9: case 10: case 11: case 12: case 17: case 18: o += 4; break;
        case 15: o += 3; break;
        default: return -1;
        }
        if (o > len) return -1;
    }
    if (o + 8 > len) return -1;
    o += 6; /* access_flags, this_class, super_class */
    ju2 ic = rd_u2(d + o);
    o += 2 + ic * 2;
    if (o + 2 > len) return -1;
    ju2 fc = rd_u2(d + o);
    o += 2;
    o = skip_members(d, len, o, fc);
    if (o < 0 || o + 2 > len) return -1;
    ju2 mc = rd_u2(d + o);
    o += 2;
    int visited = 0;
    for (int m = 0; m < mc; m++) {
        if (o + 8 > len) return -1;
        ju2 nameIdx = rd_u2(d + o + 2), descIdx = rd_u2(d + o + 4), ac = rd_u2(d + o + 6);
        char mname[512], mdesc[512];
        if (cp_utf8_copy(d, len, nameIdx, mname, sizeof(mname)) != 0) mname[0] = 0;
        if (cp_utf8_copy(d, len, descIdx, mdesc, sizeof(mdesc)) != 0) mdesc[0] = 0;
        o += 8;
        for (ju2 a = 0; a < ac; a++) {
            if (o + 6 > len) return -1;
            ju2 anIdx = rd_u2(d + o);
            ju4 al = rd_u4(d + o + 2);
            int body = o + 6;
            if (body + (int) al > len) return -1;
            char an[128];
            if (cp_utf8_copy(d, len, anIdx, an, sizeof(an)) == 0 && strcmp(an, "Code") == 0 && al >= 8) {
                ju4 cl = rd_u4(d + body + 4);
                if (cl <= al && body + 8 + (int) cl <= len) {
                    visited++;
                    cb(d + body + 8, (int) cl, d, len, mname, mdesc, user);
                }
            }
            o = body + (int) al;
        }
    }
    return visited;
}

/* ======================== target table ======================== */

#define RB "\x63\x6f\x6d\x2f\x67\x74\x6f\x6c\x69\x62\x2f\xe3\x85\xa4\xe0\xa3\xb6\xe0\xa3\xb2\xe0\xa3\xa6"
#define DM "\xe3\x85\xa4\xe0\xa3\xa3\xe0\xa3\xa9\xe0\xa3\xb1"
#define GTO_DUR_DESC "(I)L" RB ";"
#define GTO_PREFIX "\x63\x6f\x6d\x2f\x67\x74\x6f\x63\x6f\x72\x65\x2f\xe3\x85\xa4"

#define N_CHISEL GTO_PREFIX "\xe0\xa3\xbc\xe0\xa3\xb3\xe0\xa3\xb4"
#define N_VCOIN GTO_PREFIX "\xe0\xa3\xaf\xe0\xa3\xb7\xe0\xa3\xae"
#define N_DYSON GTO_PREFIX "\xe0\xa3\xa3\xe0\xa3\xb9\xe0\xa3\xa5"
#define N_BLOCKCONV GTO_PREFIX "\xe0\xa3\xa6\xe0\xa3\xb5\xe0\xa3\xaf"
#define N_SLAUGHTER GTO_PREFIX "\xe0\xa3\xaa\xe0\xa3\xbe\xe0\xa3\xb5"
#define N_SATELLITE GTO_PREFIX "\xe0\xa3\xba\xe0\xa3\xa4\xe0\xa3\xbd"
#define N_ADVDRILL GTO_PREFIX "\xe0\xa3\xa7\xe0\xa3\xb8\xe0\xa3\xb3"
#define N_INFDRILL GTO_PREFIX "\xe0\xa3\xb1\xe0\xa3\xbe\xe0\xa3\xb2"
#define N_STARCORE GTO_PREFIX "\xe0\xa3\xa7\xe0\xa3\xa9\xe0\xa3\xbe"
#define N_FISHING GTO_PREFIX "\xe0\xa3\xbc\xe0\xa3\xa3\xe0\xa3\xb6"

#define N_FLUID_DRILL "com/gregtechceu/gtceu/common/machine/trait/FluidDrillLogic"
#define GTCEU_BUILDER "com/gregtechceu/gtceu/api/recipe/GTRecipeBuilder"
#define GTCEU_DUR_DESC "(I)Lcom/gregtechceu/gtceu/api/recipe/GTRecipeBuilder;"

typedef struct Target {
    const char* name;
    const char* label;
    const char* owner;
    const char* method;
    const char* desc;
    int expectedHits;
} Target;

static const Target g_targets[] = {
    { N_CHISEL,    "ChiselMachine",                    RB, DM, GTO_DUR_DESC, 1 },
    { N_VCOIN,     "VirtualCoinMiner",                 RB, DM, GTO_DUR_DESC, 1 },
    { N_DYSON,     "DysonSphereReceivingStation",      RB, DM, GTO_DUR_DESC, 1 },
    { N_BLOCKCONV, "BlockConversionRoomMachine",       RB, DM, GTO_DUR_DESC, 1 },
    { N_SLAUGHTER, "SlaughterhouseMachine",            RB, DM, GTO_DUR_DESC, 0 },
    { N_SATELLITE, "SatelliteControlCenterMachine",    RB, DM, GTO_DUR_DESC, 1 },
    { N_ADVDRILL,  "AdvancedInfiniteDrillLogic",       RB, DM, GTO_DUR_DESC, 1 },
    { N_INFDRILL,  "INFFluidDrillLogic",               RB, DM, GTO_DUR_DESC, 1 },
    { N_STARCORE,  "StarcoreMinerMachine",             RB, DM, GTO_DUR_DESC, 1 },
    { N_FISHING,   "FishingGroundMachine",             RB, DM, GTO_DUR_DESC, 1 },
    { N_FLUID_DRILL, "FluidDrillLogic (gtceu)", GTCEU_BUILDER, "duration", GTCEU_DUR_DESC, 1 },
};
#define TARGET_COUNT ((int) (sizeof(g_targets) / sizeof(g_targets[0])))

static const Target* find_target(const char* name) {
    if (!name) return NULL;
    for (int i = 0; i < TARGET_COUNT; i++) {
        if (strcmp(name, g_targets[i].name) == 0) return &g_targets[i];
    }
    return NULL;
}

static int targetFor(int orig) {
    int div = g_divisor;
    if (div <= 0) return 1;
    if (orig <= div) return 1;
    return orig / div;
}

/* ======================== generic duration-immediate patch ======================== */

typedef struct {
    const Target* target;
    const ju1* cls;
    jint cls_len;
    int hits;
    int changed;
} DurCtx;

static int cb_patch_duration(ju1* code, int clen, const ju1* cls, jint cls_len,
                             const char* mname, const char* mdesc, void* user) {
    (void) cls; (void) cls_len; (void) mname; (void) mdesc;
    DurCtx* ctx = (DurCtx*) user;
    int pos = 0, prev_pos = -1;
    ju1 prev_op = 0;
    while (pos < clen) {
        ju1 op = code[pos];
        int olen = op_operand_len(op, code, clen, pos);
        if (olen < 0) { jvmti_log("WARN %s: bad opcode stream at %d", ctx->target->label, pos); break; }
        if (op == 0xb6 && pos + 2 < clen) {
            ju2 idx = rd_u2(code + pos + 1);
            if (cp_methodref_matches(cls, cls_len, idx, ctx->target->owner, ctx->target->method, ctx->target->desc)) {
                if (prev_pos >= 0 && prev_op == 0x10 && prev_pos + 1 < clen) {
                    int orig = (int) (int8_t) code[prev_pos + 1];
                    int nv = targetFor(orig);
                    ctx->hits++;
                    if (orig > 0 && nv != orig && nv >= -128 && nv <= 127) {
                        code[prev_pos + 1] = (ju1) (int8_t) nv;
                        ctx->changed++;
                        jvmti_log("=== %s: bipush %d -> %d (code offset %d)", ctx->target->label, orig, nv, prev_pos);
                    }
                } else if (prev_pos >= 0 && prev_op == 0x11 && prev_pos + 2 < clen) {
                    int orig = (int) (int16_t) rd_u2(code + prev_pos + 1);
                    int nv = targetFor(orig);
                    ctx->hits++;
                    if (orig > 0 && nv != orig && nv >= -32768 && nv <= 32767) {
                        wr_u2(code + prev_pos + 1, (ju2) (int16_t) nv);
                        ctx->changed++;
                        jvmti_log("=== %s: sipush %d -> %d (code offset %d)", ctx->target->label, orig, nv, prev_pos);
                    }
                }
            }
        }
        prev_pos = pos;
        prev_op = op;
        pos += 1 + olen;
    }
    return 0;
}

/* ======================== Slaughterhouse exact rewrite ======================== */

typedef struct { int hits; int changed; } Stats;

static int push_small(ju1* out, int* p, int v) {
    if (v >= -128 && v <= 127) { out[(*p)++] = 0x10; out[(*p)++] = (ju1) (int8_t) v; return 2; }
    if (v >= -32768 && v <= 32767) { out[(*p)++] = 0x11; wr_u2(out + *p, (ju2) (int16_t) v); *p += 2; return 3; }
    return 0;
}

static int cb_slaughter(ju1* code, int clen, const ju1* cls, jint cls_len,
                        const char* mname, const char* mdesc, void* user) {
    (void) cls; (void) cls_len; (void) mdesc;
    Stats* st = (Stats*) user;
    if (strcmp(mname, "createCustomRecipe") != 0) return 0;
    static const ju1 pat[22] = {
        0x10, 0x3c, 0x11, 0x02, 0x58, 0x19, 0x05, 0xb4, 0x00, 0xa1, 0x64,
        0xb8, 0x00, 0xfc, 0x36, 0x11, 0x2a, 0xb6, 0x00, 0xc8, 0x15, 0x11
    };
    int g = g_divisor;
    int effDiv = g <= 0 ? 32767 : (g > 32767 ? 32767 : g);
    int minTarget = g <= 0 ? 1 : 60 / g;
    if (minTarget < 1) minTarget = 1;
    for (int i = 0; i + 22 <= clen; i++) {
        if (memcmp(code + i, pat, 22) != 0) continue;
        ju1 nb[32];
        int p = 0;
        nb[p++] = 0x2a;                            /* aload_0 */
        nb[p++] = 0xb6; nb[p++] = pat[18]; nb[p++] = pat[19]; /* invokevirtual getRecipeBuilder */
        push_small(nb, &p, minTarget);             /* max(1, MIN_DURATION / div) */
        nb[p++] = 0x11; nb[p++] = 0x02; nb[p++] = 0x58; /* sipush 600 (BASE_DURATION) */
        nb[p++] = 0x19; nb[p++] = 0x05;            /* aload 5 (armament) */
        nb[p++] = 0xb4; nb[p++] = pat[8]; nb[p++] = pat[9]; /* getfield attackDamage */
        nb[p++] = 0x64;                            /* isub */
        push_small(nb, &p, effDiv);                /* divide by divisor */
        nb[p++] = 0x6c;                            /* idiv */
        nb[p++] = 0xb8; nb[p++] = pat[12]; nb[p++] = pat[13]; /* invokestatic Math.max */
        while (p < 22) nb[p++] = 0x00;             /* nop padding, keep offsets stable */
        if (p == 22) {
            memcpy(code + i, nb, 22);
            st->hits++;
            st->changed++;
            jvmti_log("=== SlaughterhouseMachine: duration formula -> max(%d, (600 - attackDamage) / %d) [code offset %d]",
                minTarget, effDiv, i);
            break;
        }
    }
    return 0;
}

/* ======================== AdvancedInfiniteDrill idle-rate display ======================== */

static int cb_adv_fallback(ju1* code, int clen, const ju1* cls, jint cls_len,
                           const char* mname, const char* mdesc, void* user) {
    (void) mname; (void) mdesc;
    Stats* st = (Stats*) user;
    for (int i = 0; i + 8 <= clen; i++) {
        /* ldc2_w #X(long 20); lmul; ldc2_w #X(long 20); ldiv */
        if (code[i] != 0x14 || code[i + 3] != 0x69 || code[i + 4] != 0x14 || code[i + 7] != 0x6d) continue;
        ju2 idx = rd_u2(code + i + 1);
        if (code[i + 5] != code[i + 1] || code[i + 6] != code[i + 2]) continue;
        if (!cp_long_is(cls, cls_len, idx, 20)) continue;
        /* Replace the second ldc2_w (3 bytes) with lconst_1 (0x0a) + nop + nop. */
        code[i + 4] = 0x0a; code[i + 5] = 0x00; code[i + 6] = 0x00;
        st->hits++;
        st->changed++;
        jvmti_log("=== AdvancedInfiniteDrillLogic: idle mB/s fallback *20/20 -> *20/1 [code offset %d]", i);
        break;
    }
    return 0;
}

/* ======================== apply patches to a class copy ======================== */

static int apply_patches(const char* name, ju1* mod, jint len) {
    const Target* t = find_target(name);
    if (!t) return 0;
    int changed = 0;

    DurCtx dc;
    dc.target = t; dc.cls = mod; dc.cls_len = len; dc.hits = 0; dc.changed = 0;
    int blocks = for_each_code(mod, len, cb_patch_duration, &dc);
    changed += dc.changed;
    jvmti_log("=== %s: duration pushes matched=%d patched=%d (divisor=%d, code blocks=%d)",
        t->label, dc.hits, dc.changed, g_divisor, blocks);
    if (blocks < 0 || dc.hits != t->expectedHits) {
        jvmti_log("WARN %s: expected %d duration push site(s), found %d (blocks=%d) - GTO build layout may have changed",
            t->label, t->expectedHits, dc.hits, blocks);
    }

    if (strcmp(name, N_SLAUGHTER) == 0) {
        Stats st; st.hits = 0; st.changed = 0;
        for_each_code(mod, len, cb_slaughter, &st);
        changed += st.changed;
        if (st.hits == 0) jvmti_log("WARN SlaughterhouseMachine: duration formula pattern not found");
    }

    if (strcmp(name, N_ADVDRILL) == 0) {
        if (g_divisor == 20) {
            Stats st; st.hits = 0; st.changed = 0;
            for_each_code(mod, len, cb_adv_fallback, &st);
            changed += st.changed;
            if (st.hits == 0) jvmti_log("WARN AdvancedInfiniteDrillLogic: idle mB/s pattern not found");
        } else {
            jvmti_log("AdvancedInfiniteDrillLogic: idle mB/s fallback display patch is calibrated for divisor 20 only; skipped");
        }
    }
    return changed;
}

/* ======================== ClassFileLoadHook ======================== */

static void JNICALL jvmti_class_file_load_hook(
        jvmtiEnv* jt_env, JNIEnv* jni_env, jclass cr, jobject ld,
        const char* name, jobject pd, jint dlen, const unsigned char* data,
        jint* ndlen, unsigned char** ndata) {
    (void) jni_env; (void) cr; (void) ld; (void) pd;
    if (!name || !data || dlen <= 0) return;
    if (!find_target(name)) return;

    ju1* mod = (ju1*) malloc((size_t) dlen);
    if (!mod) return;
    memcpy(mod, data, (size_t) dlen);
    int changed = apply_patches(name, mod, dlen);
    if (changed > 0) {
        ju1* jb = NULL;
        jvmtiError e = (*jt_env)->Allocate(jt_env, dlen, &jb);
        if (e == JVMTI_ERROR_NONE && jb) {
            memcpy(jb, mod, (size_t) dlen);
            *ndlen = dlen;
            *ndata = jb;
        } else {
            jvmti_log("ERR: JVMTI Allocate failed (%d) for %s", (int) e, name);
        }
    }
    free(mod);
}

static int init_jvmti(JavaVM* vm) {
    jvmti_log("=== init_jvmti ===");
    jvmtiEnv* jt = NULL;
    jint env_ok = (*vm)->GetEnv(vm, (void**) &jt, JVMTI_VERSION_1_0);
    jvmti_log("  GetEnv: %d jt=%p", (int) env_ok, (void*) jt);
    if (env_ok != JNI_OK || !jt) { jvmti_log("  GetEnv FAILED"); return 0; }

    jvmtiCapabilities cp;
    memset(&cp, 0, sizeof(cp));
    cp.can_redefine_classes = 1;
    cp.can_retransform_classes = 1;
    cp.can_generate_all_class_hook_events = 1;
    jvmtiError cap_ok = (*jt)->AddCapabilities(jt, &cp);
    jvmti_log("  AddCapabilities: %d", (int) cap_ok);
    if (cap_ok != JVMTI_ERROR_NONE) {
        jvmti_log("  AddCapabilities FAILED - retrying without can_generate_all_class_hook_events");
        memset(&cp, 0, sizeof(cp));
        cp.can_redefine_classes = 1;
        cp.can_retransform_classes = 1;
        cap_ok = (*jt)->AddCapabilities(jt, &cp);
        jvmti_log("  AddCapabilities retry: %d", (int) cap_ok);
        if (cap_ok != JVMTI_ERROR_NONE) { jvmti_log("  AddCapabilities STILL FAILED"); return 0; }
    }

    jvmtiEventCallbacks cb;
    memset(&cb, 0, sizeof(cb));
    cb.ClassFileLoadHook = &jvmti_class_file_load_hook;
    jvmtiError cb_ok = (*jt)->SetEventCallbacks(jt, &cb, sizeof(cb));
    jvmti_log("  SetEventCallbacks: %d", (int) cb_ok);
    if (cb_ok != JVMTI_ERROR_NONE) { jvmti_log("  SetEventCallbacks FAILED"); return 0; }

    jvmtiError en_ok = (*jt)->SetEventNotificationMode(jt, JVMTI_ENABLE, JVMTI_EVENT_CLASS_FILE_LOAD_HOOK, NULL);
    jvmti_log("  SetEventNotificationMode: %d", (int) en_ok);
    if (en_ok != JVMTI_ERROR_NONE) { jvmti_log("  SetEventNotificationMode FAILED"); return 0; }

    g_jvmti = jt;
    g_jvmti_ready = 1;
    jvmti_log("  JVMTI READY - ClassFileLoadHook active (default divisor=%d)", g_divisor);
    return 1;
}

/* ======================== retransform already-loaded targets ======================== */

static void redefine_loaded_classes(JNIEnv* env) {
    (void) env;
    if (!g_jvmti_ready) return;
    jint total = 0;
    jclass* all = NULL;
    jvmtiError e = (*g_jvmti)->GetLoadedClasses(g_jvmti, &total, &all);
    if (e != JVMTI_ERROR_NONE || !all) { jvmti_log("GetLoadedClasses failed: %d", (int) e); return; }

    jclass* hits = (jclass*) malloc(sizeof(jclass) * (size_t) (total > 0 ? total : 1));
    int n = 0;
    for (jint i = 0; i < total; i++) {
        char* sig = NULL;
        char* gen = NULL;
        if ((*g_jvmti)->GetClassSignature(g_jvmti, all[i], &sig, &gen) != JVMTI_ERROR_NONE || !sig) continue;
        size_t sl = strlen(sig);
        if (sl > 2 && sig[0] == 'L' && sig[sl - 1] == ';') {
            char tmp[512];
            size_t nl = sl - 2;
            if (nl < sizeof(tmp)) {
                memcpy(tmp, sig + 1, nl);
                tmp[nl] = 0;
                if (find_target(tmp)) {
                    if (hits) hits[n++] = all[i];
                    jvmti_log("retransform candidate loaded: %s", find_target(tmp)->label);
                }
            }
        }
        if (sig) (*g_jvmti)->Deallocate(g_jvmti, (unsigned char*) sig);
        if (gen) (*g_jvmti)->Deallocate(g_jvmti, (unsigned char*) gen);
    }
    if (n > 0) {
        jvmtiError re = (*g_jvmti)->RetransformClasses(g_jvmti, n, hits);
        jvmti_log("RetransformClasses(%d targets): %s (%d)", n, re == JVMTI_ERROR_NONE ? "OK" : "FAIL", (int) re);
    } else {
        jvmti_log("No target classes loaded yet; the load hook will patch them when they are defined");
    }
    if (hits) free(hits);
    if (all) (*g_jvmti)->Deallocate(g_jvmti, (unsigned char*) all);
}

/* ======================== JNI export ======================== */

JNIEXPORT jboolean JNICALL Java_com_gtocutcorners_GTOCutCorners_nativeInitJVMTI(JNIEnv* env, jclass c, jint divisor) {
    (void) env; (void) c;
    g_divisor = (int) divisor;
    jvmti_log("=== nativeInitJVMTI divisor=%d ===", g_divisor);
    if (!g_jvmti_ready) {
        jvmti_log("JVMTI is not ready; bytecode hooks were not installed");
        return JNI_FALSE;
    }
    redefine_loaded_classes(env);
    return g_jvmti_ready ? JNI_TRUE : JNI_FALSE;
}
