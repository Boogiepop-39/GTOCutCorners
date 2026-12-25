#include <jni.h>
#include <jvmti.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>

/*
 * GTOCutCorners native recipe patcher for GTOCore 0.6.0 (gtocore 26.12.11 / gtceu 26.12.10).
 *
 * Mass-patches GTRecipeDefinition.duration in place. Recipes are enumerated from the
 * global GTRecipeDefinition.RECIPES map, which gtceu's GTRecipeBuilder.save() fills
 * for every registered recipe. If that map yields too few entries we fall back to
 * iterating GTRegistries.RECIPE_TYPES and every GTRecipeType.recipes map.
 */

static FILE* lf = NULL;
static void L(const char* m) {
    printf("%s\n", m);
    if (lf) { fprintf(lf, "%s\n", m); fflush(lf); }
}

static JavaVM* g_jvm = NULL;
static int init_jvmti(JavaVM* vm);

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved) {
    (void) reserved;
    g_jvm = vm;
    lf = fopen("gtocutcorners_watchdog.log", "a");
    L("[NATIVE] ======== JNI_OnLoad: vm saved, g_jvm set ========");
    int jvmti_ok = init_jvmti(vm);
    char b[128];
    snprintf(b, sizeof(b), "[NATIVE] init_jvmti returned: %d (0=fail, 1=success)", jvmti_ok);
    L(b);
    if (lf) { fclose(lf); lf = NULL; }
    return JNI_VERSION_1_8;
}

static jint listSize(JNIEnv* e, jobject list) {
    if (!list) return -1;
    jclass c = (*e)->GetObjectClass(e, list);
    jmethodID mid = (*e)->GetMethodID(e, c, "size", "()I");
    if (!mid) return -1;
    return (*e)->CallIntMethod(e, list, mid);
}

/* Values view of GTRecipeDefinition.RECIPES (O2OOpenCacheHashMap extends fastutil map). */
static jobject collectFromGlobalMap(JNIEnv* e) {
    jclass defC = (*e)->FindClass(e, "com/gregtechceu/gtceu/api/recipe/GTRecipeDefinition");
    if (!defC) { (*e)->ExceptionClear(e); L("[NATIVE] GTRecipeDefinition class not found"); return NULL; }

    jfieldID recF = (*e)->GetStaticFieldID(e, defC, "RECIPES",
        "Lcom/gto/fastcollection/fastutil/O2OOpenCacheHashMap;");
    if (!recF) { (*e)->ExceptionClear(e); L("[NATIVE] GTRecipeDefinition.RECIPES field not found"); return NULL; }

    jobject map = (*e)->GetStaticObjectField(e, defC, recF);
    if (!map) { L("[NATIVE] GTRecipeDefinition.RECIPES is null"); return NULL; }

    jclass mapC = (*e)->GetObjectClass(e, map);
    jmethodID valuesM = (*e)->GetMethodID(e, mapC, "values", "()Lit/unimi/dsi/fastutil/objects/ObjectCollection;");
    if (!valuesM) {
        (*e)->ExceptionClear(e);
        valuesM = (*e)->GetMethodID(e, mapC, "values", "()Ljava/util/Collection;");
    }
    if (!valuesM) { (*e)->ExceptionClear(e); L("[NATIVE] RECIPES.values() not found"); return NULL; }

    jobject values = (*e)->CallObjectMethod(e, map, valuesM);
    if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); L("[NATIVE] RECIPES.values() threw"); return NULL; }
    return values;
}

/*
 * Fallback: walk GTRegistries.RECIPE_TYPES (datasynclib Registry.values()), then read each
 * GTRecipeType.recipes map and merge its values into an ArrayList.
 */
static jobject collectFromRegistry(JNIEnv* e) {
    jclass grCls = (*e)->FindClass(e, "com/gregtechceu/gtceu/api/registry/GTRegistries");
    if (!grCls) { (*e)->ExceptionClear(e); L("[NATIVE] GTRegistries class not found"); return NULL; }

    jfieldID rtf = (*e)->GetStaticFieldID(e, grCls, "RECIPE_TYPES",
        "Lcom/gregtechceu/gtceu/api/registry/GTRegistry$RL;");
    if (!rtf) { (*e)->ExceptionClear(e); L("[NATIVE] GTRegistries.RECIPE_TYPES field not found"); return NULL; }

    jobject registry = (*e)->GetStaticObjectField(e, grCls, rtf);
    if (!registry) { L("[NATIVE] RECIPE_TYPES registry is null"); return NULL; }

    jclass regC = (*e)->GetObjectClass(e, registry);
    jmethodID setValuesM = (*e)->GetMethodID(e, regC, "values", "()Ljava/util/Set;");
    if (!setValuesM) { (*e)->ExceptionClear(e); L("[NATIVE] registry.values() not found"); return NULL; }

    jobject typesSet = (*e)->CallObjectMethod(e, registry, setValuesM);
    if (!typesSet) { (*e)->ExceptionClear(e); L("[NATIVE] registry.values() returned null"); return NULL; }

    jint typeCount = listSize(e, typesSet);
    char buf[256];
    snprintf(buf, sizeof(buf), "[NATIVE] registry reports %d recipe types", (int) typeCount);
    L(buf);

    jclass setC = (*e)->GetObjectClass(e, typesSet);
    jmethodID toArrayM = (*e)->GetMethodID(e, setC, "toArray", "()[Ljava/lang/Object;");
    jobjectArray typesArr = (jobjectArray) (*e)->CallObjectMethod(e, typesSet, toArrayM);
    if (!typesArr) { (*e)->ExceptionClear(e); L("[NATIVE] registry.values().toArray failed"); return NULL; }

    jclass alC = (*e)->FindClass(e, "java/util/ArrayList");
    jmethodID alInit = (*e)->GetMethodID(e, alC, "<init>", "()V");
    jmethodID alAddAll = (*e)->GetMethodID(e, alC, "addAll", "(Ljava/util/Collection;)Z");
    jobject all = (*e)->NewObject(e, alC, alInit);

    jclass rtCls = (*e)->FindClass(e, "com/gregtechceu/gtceu/api/recipe/GTRecipeType");
    if (!rtCls) { (*e)->ExceptionClear(e); L("[NATIVE] GTRecipeType class not found"); return all; }
    jfieldID recipesFld = (*e)->GetFieldID(e, rtCls, "recipes", "Ljava/util/Map;");
    if (!recipesFld) { (*e)->ExceptionClear(e); L("[NATIVE] GTRecipeType.recipes field not found"); return all; }

    jint len = (*e)->GetArrayLength(e, typesArr);
    int typesWithMap = 0;
    for (jint i = 0; i < len; i++) {
        jobject rt = (*e)->GetObjectArrayElement(e, typesArr, i);
        if (!rt) continue;
        if (!(*e)->IsInstanceOf(e, rt, rtCls)) {
            (*e)->ExceptionClear(e);
            continue;
        }
        jobject map = (*e)->GetObjectField(e, rt, recipesFld);
        if (!map) continue;
        jclass mapC = (*e)->GetObjectClass(e, map);
        jmethodID valuesM = (*e)->GetMethodID(e, mapC, "values", "()Ljava/util/Collection;");
        if (!valuesM) { (*e)->ExceptionClear(e); continue; }
        jobject values = (*e)->CallObjectMethod(e, map, valuesM);
        if (!values) { (*e)->ExceptionClear(e); continue; }
        typesWithMap++;
        (*e)->CallBooleanMethod(e, all, alAddAll, values);
        if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
    }
    snprintf(buf, sizeof(buf), "[NATIVE] registry walk: %d/%d types had recipe maps, %d recipes",
        typesWithMap, (int) len, (int) listSize(e, all));
    L(buf);
    return all;
}

static jobject collectRecipes(JNIEnv* e) {
    jobject coll = collectFromGlobalMap(e);
    jint n = listSize(e, coll);
    if (n < 0) {
        if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
        L("[NATIVE] global RECIPES map unavailable, using registry walk");
        coll = NULL;
    } else {
        char buf[160];
        snprintf(buf, sizeof(buf), "[NATIVE] global GTRecipeDefinition.RECIPES size=%d", (int) n);
        L(buf);
        if (n >= 1000) return coll;
        L("[NATIVE] global map too small, using registry walk instead");
    }
    jobject fb = collectFromRegistry(e);
    jint fn = listSize(e, fb);
    if (fn > 0) return fb;
    return coll ? coll : fb;
}

/* Identity-keyed snapshot of original durations (prevents double division on retries). */
typedef struct SnapEntry { jobject ref; jint orig; } SnapEntry;
static SnapEntry* snapTable = NULL;
static size_t snapCap = 0, snapUsed = 0;

static size_t snapHash(jobject o) { return (size_t) (((uintptr_t) o) * 2654435761u); }
static void snapInsert(JNIEnv* e, jobject d, jint orig);

static void snapGrow(JNIEnv* e) {
    size_t newCap = snapCap ? snapCap * 2 : 65536;
    SnapEntry* old = snapTable;
    size_t oldCap = snapCap;
    snapTable = (SnapEntry*) calloc(newCap, sizeof(SnapEntry));
    if (!snapTable) { snapTable = old; snapCap = oldCap; return; }
    snapCap = newCap;
    snapUsed = 0;
    for (size_t i = 0; i < oldCap; i++) {
        if (old[i].ref) snapInsert(e, old[i].ref, old[i].orig);
    }
    free(old);
}

static void snapInsert(JNIEnv* e, jobject d, jint orig) {
    if (!d) return;
    if (snapCap == 0 || snapUsed * 10 >= snapCap * 7) snapGrow(e);
    if (!snapTable) return;
    size_t idx = snapHash(d) & (snapCap - 1);
    while (snapTable[idx].ref) {
        if (snapTable[idx].ref == d) { snapTable[idx].orig = orig; return; }
        idx = (idx + 1) & (snapCap - 1);
    }
    jobject g = (*e)->NewGlobalRef(e, d);
    if (!g) { (*e)->ExceptionClear(e); return; }
    snapTable[idx].ref = g;
    snapTable[idx].orig = orig;
    snapUsed++;
}

static int snapLookup(jobject d, jint* outOrig) {
    if (!snapTable || !d) return 0;
    size_t idx = snapHash(d) & (snapCap - 1);
    while (snapTable[idx].ref) {
        if (snapTable[idx].ref == d) { *outOrig = snapTable[idx].orig; return 1; }
        idx = (idx + 1) & (snapCap - 1);
    }
    return 0;
}

/* divisor <= 0 means force 1 tick; otherwise max(1, orig / divisor). */
static jint computeTarget(JNIEnv* e, jobject d, jint live, jint divisor) {
    jint orig;
    if (!snapLookup(d, &orig)) {
        orig = live;
        snapInsert(e, d, orig);
    }
    if (divisor <= 0) return 1;
    if (orig <= divisor) return 1;
    return orig / divisor;
}

/* Keep in sync with GTOCutCorners.EXCLUDED_TYPES in Java. */
static int isExcludedType(const char* rid) {
    if (!rid) return 0;
    const char* colon = strchr(rid, ':');
    char typeName[128];
    if (colon) {
        const char* typeStart = colon + 1;
        const char* slash = strchr(typeStart, '/');
        if (slash) {
            size_t len = (size_t) (slash - typeStart);
            if (len >= sizeof(typeName)) len = sizeof(typeName) - 1;
            memcpy(typeName, typeStart, len);
            typeName[len] = '\0';
        } else {
            strncpy(typeName, typeStart, sizeof(typeName) - 1);
            typeName[sizeof(typeName) - 1] = '\0';
        }
    } else {
        int j;
        for (j = 0; rid[j] && j < (int) (sizeof(typeName) - 1); j++)
            typeName[j] = (rid[j] >= 'A' && rid[j] <= 'Z') ? rid[j] + 32 : rid[j];
        typeName[j] = '\0';
    }

    static const char* genTypes[] = {
        "combustion_generator", "gas_turbine", "steam_turbine",
        "plasma_generator", "thermal_generator", "semi_fluid_generator",
        "supercritical_steam_turbine", "rocket_engine", "large_boiler",
        "steam_boiler",
        "naquadah_reactor", "hyper_reactor", "advanced_hyper_reactor",
        "large_naquadah_reactor", "mana_garden", "annihilate_generator",
        "fuel_cell_energy_absorption",
        "fuel_cell_energy_transfer", "fuel_cell_energy_release",
        "space_elevator",
        "scanner", "world_data_scanner", "radiation_hatch", "space_probe_surface_reception",
        "rock_breaker", "heat_exchanger",
        NULL
    };
    for (int i = 0; genTypes[i] != NULL; i++) {
        if (strcmp(typeName, genTypes[i]) == 0) return 1;
    }
    if (!colon) {
        for (int i = 0; genTypes[i] != NULL; i++) {
            if (strstr(typeName, genTypes[i])) return 1;
        }
    }
    return 0;
}

static int excludedByRecipe(JNIEnv* e, jobject d, jobject rl, jmethodID objToString) {
    if (!rl) return 0;
    jstring rs = (jstring) (*e)->CallObjectMethod(e, rl, objToString);
    if (!rs) { (*e)->ExceptionClear(e); return 0; }
    const char* s = (*e)->GetStringUTFChars(e, rs, NULL);
    int ex = s ? isExcludedType(s) : 0;
    if (s) (*e)->ReleaseStringUTFChars(e, rs, s);
    return ex;
}

/* ======================== JNI exports ======================== */

JNIEXPORT jobject JNICALL Java_com_gtocutcorners_GTOCutCorners_getRecipeCollection
    (JNIEnv* e, jclass cls) {
    (void) cls;
    lf = fopen("gtocutcorners_native.log", "w");
    L("[NATIVE] getRecipeCollection");
    jobject coll = collectRecipes(e);
    if (listSize(e, coll) < 0) {
        if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
        L("[NATIVE] ERR: recipe collection unavailable");
        coll = NULL;
    }
    if (lf) { fclose(lf); lf = NULL; }
    return coll;
}

JNIEXPORT jint JNICALL Java_com_gtocutcorners_GTOCutCorners_nativeSetIntField
    (JNIEnv* e, jclass cls, jobject obj, jstring fieldName, jint val) {
    (void) cls;
    const char* fn = (*e)->GetStringUTFChars(e, fieldName, NULL);
    jclass oc = (*e)->GetObjectClass(e, obj);
    jfieldID fid = (*e)->GetFieldID(e, oc, fn, "I");
    jint old = 0;
    if (fid) { old = (*e)->GetIntField(e, obj, fid); (*e)->SetIntField(e, obj, fid, val); }
    else (*e)->ExceptionClear(e);
    (*e)->ReleaseStringUTFChars(e, fieldName, fn);
    return old;
}

JNIEXPORT jint JNICALL Java_com_gtocutcorners_GTOCutCorners_nativeMassPatch
    (JNIEnv* e, jclass cls, jint divisor) {
    (void) cls;
    lf = fopen("gtocutcorners_native.log", "w");
    {
        char ib[160];
        snprintf(ib, sizeof(ib), "[NATIVE] Mass patch (GTO 0.6.0) divisor=%d%s",
            (int) divisor, divisor <= 0 ? " (force 1 tick)" : "");
        L(ib);
    }
    jobject coll = collectRecipes(e);
    jint sz = listSize(e, coll);
    if (!coll || sz <= 0) {
        if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
        L("[NATIVE] ERR: no recipes collected");
        if (lf) { fclose(lf); lf = NULL; }
        return -1;
    }
    {
        char buf[128];
        snprintf(buf, sizeof(buf), "[NATIVE] collection size=%d", (int) sz);
        L(buf);
    }

    jclass defC = (*e)->FindClass(e, "com/gregtechceu/gtceu/api/recipe/GTRecipeDefinition");
    if (!defC) { (*e)->ExceptionClear(e); L("[NATIVE] ERR: GTRecipeDefinition missing"); if (lf) { fclose(lf); lf = NULL; } return -1; }
    jfieldID durF = (*e)->GetFieldID(e, defC, "duration", "I");
    jmethodID getOutputEUt = (*e)->GetMethodID(e, defC, "getOutputEUt", "()J");
    if (!getOutputEUt) { (*e)->ExceptionClear(e); L("[NATIVE] WARN: getOutputEUt not readable, name exclusion only"); }
    jfieldID rtFld = (*e)->GetFieldID(e, defC, "recipeType", "Lcom/gregtechceu/gtceu/api/recipe/GTRecipeType;");
    jfieldID idFld = (*e)->GetFieldID(e, defC, "id", "Lnet/minecraft/resources/ResourceLocation;");
    if (!durF || !rtFld || !idFld) { (*e)->ExceptionClear(e); L("[NATIVE] ERR: GTRecipeDefinition layout mismatch"); if (lf) { fclose(lf); lf = NULL; } return -1; }
    L("[NATIVE] duration field = GTRecipeDefinition.duration (I)");

    jclass rtCls = (*e)->FindClass(e, "com/gregtechceu/gtceu/api/recipe/GTRecipeType");
    jfieldID regNameFld = (*e)->GetFieldID(e, rtCls, "registryName", "Lnet/minecraft/resources/ResourceLocation;");
    if (!regNameFld) { (*e)->ExceptionClear(e); L("[NATIVE] WARN: GTRecipeType.registryName not readable, id-only exclusion"); }

    if ((*e)->PushLocalFrame(e, sz + 1024) < 0) {
        L("[NATIVE] ERR: PushLocalFrame failed");
        if (lf) { fclose(lf); lf = NULL; }
        return -1;
    }
    jclass colC = (*e)->GetObjectClass(e, coll);
    jmethodID toArrayM = (*e)->GetMethodID(e, colC, "toArray", "()[Ljava/lang/Object;");
    jobjectArray arr = (jobjectArray) (*e)->CallObjectMethod(e, coll, toArrayM);
    if (!arr) { (*e)->ExceptionClear(e); L("[NATIVE] ERR: toArray failed"); (*e)->PopLocalFrame(e, NULL); if (lf) { fclose(lf); lf = NULL; } return -1; }
    jint len = (*e)->GetArrayLength(e, arr);

    jclass objC = (*e)->FindClass(e, "java/lang/Object");
    jmethodID objToString = (*e)->GetMethodID(e, objC, "toString", "()Ljava/lang/String;");

    int dC = 0, genSkip = 0, eutSkip = 0, errSkip = 0;
    for (jint i = 0; i < len; i++) {
        jobject d = (*e)->GetObjectArrayElement(e, arr, i);
        if (!d) continue;
        if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); errSkip++; continue; }

        if (getOutputEUt) {
            jlong eut = (*e)->CallLongMethod(e, d, getOutputEUt);
            if ((*e)->ExceptionCheck(e)) { (*e)->ExceptionClear(e); errSkip++; continue; }
            if (eut > 0) { genSkip++; continue; }
        }

        jobject rt = (*e)->GetObjectField(e, d, rtFld);
        int excluded = 0;
        if (rt) {
            jobject typeName = regNameFld ? (*e)->GetObjectField(e, rt, regNameFld) : NULL;
            if (typeName) {
                excluded = excludedByRecipe(e, d, typeName, objToString);
            } else {
                if ((*e)->ExceptionCheck(e)) (*e)->ExceptionClear(e);
                excluded = excludedByRecipe(e, d, rt, objToString);
            }
        }
        if (!excluded) {
            jobject rl = (*e)->GetObjectField(e, d, idFld);
            excluded = excludedByRecipe(e, d, rl, objToString);
        }
        if (excluded) { genSkip++; continue; }

        jint dd = (*e)->GetIntField(e, d, durF);
        jint target = computeTarget(e, d, dd, divisor);
        if (dd != target) { (*e)->SetIntField(e, d, durF, target); dC++; }
        if ((i % 20000) == 0) {
            char pb[128];
            snprintf(pb, sizeof(pb), "[NATIVE] %d/%d patched=%d", (int) i, (int) len, dC);
            L(pb);
        }
    }
    (*e)->PopLocalFrame(e, NULL);
    {
        char done[256];
        snprintf(done, sizeof(done),
            "[NATIVE] DONE: %d d=%d skip=%d divisor=%d snapshot=%d (genSkip=%d errSkip=%d)",
            (int) len, dC, genSkip, (int) divisor, (int) snapUsed, genSkip, errSkip);
        L(done);
    }
    if (lf) { fclose(lf); lf = NULL; }
    return dC;
}

#include "jvmti_patch.c"
