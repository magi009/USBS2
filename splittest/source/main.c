// splittest - ¿Lee la consola los archivos partidos (carpeta con bit de archivo)?
// Crea sdmc:/switch/prueba-serpiente.nup partido en 5 trozos y comprueba que la consola
// lo trata como UN archivo. Resultado en pantalla y en sdmc:/switch/splittest.log.
//   A: prueba rapida  - 5 trozos de 1 MiB hechos a mano + marca (solo reconocimiento)
//   X: prueba completa - archivo grande creado por el propio sistema (5 trozos reales,
//      unos 17,2 GB) con marcas en cada frontera; necesita ese espacio libre.
//   +: salir
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <switch.h>

#define DIV 0xFFFF0000ULL   // tamaño de cada trozo que usa el sistema
static const char *PATH_SD = "sdmc:/switch/prueba-serpiente.nup";
static const char *PATH_FS = "/switch/prueba-serpiente.nup";

static FILE *g_log;
static int g_ok, g_fail;

static void out(const char *fmt, ...) {
    char line[256];
    va_list va;
    va_start(va, fmt);
    vsnprintf(line, sizeof(line), fmt, va);
    va_end(va);
    printf("%.79s\n", line);
    consoleUpdate(NULL);
    if (g_log) { fprintf(g_log, "%s\n", line); fflush(g_log); }
}
static void check(int cond, const char *what) {
    out("  [%s] %s", cond ? " OK " : "FALLO", what);
    if (cond) g_ok++; else g_fail++;
}

static void rm_test(void) {
    FsFileSystem *fs = fsdevGetDeviceFileSystem("sdmc");
    char p[FS_MAX_PATH] = {0};
    strcpy(p, PATH_FS);
    if (fs) {
        fsFsDeleteFile(fs, p);                      // si es archivo partido, lo borra entero
        fsFsDeleteDirectoryRecursively(fs, p);      // si quedó como carpeta normal
    }
}

static int count_parts(void) {
    // Abre la carpeta "por dentro" con la ruta del sistema de archivos (sin el bit)
    FsFileSystem *fs = fsdevGetDeviceFileSystem("sdmc");
    char p[FS_MAX_PATH] = {0};
    strcpy(p, PATH_FS);
    FsDir d;
    if (R_FAILED(fsFsOpenDirectory(fs, p, FsDirOpenMode_ReadFiles | FsDirOpenMode_ReadDirs, &d))) return -1;
    s64 n = 0;
    fsDirGetEntryCount(&d, &n);
    fsDirClose(&d);
    return (int)n;
}

static void report_stat(u64 expect) {
    struct stat st;
    int r = stat(PATH_SD, &st);
    check(r == 0, "stat() responde");
    if (r != 0) return;
    out("      tipo: %s, tamano %llu", S_ISDIR(st.st_mode) ? "CARPETA" : "archivo", (unsigned long long)st.st_size);
    check(S_ISREG(st.st_mode), "la consola lo ve como UN archivo (no como carpeta)");
    check((u64)st.st_size == expect, "el tamano es la suma de los trozos");
    FsFileSystem *fs = fsdevGetDeviceFileSystem("sdmc");
    char p[FS_MAX_PATH] = {0};
    strcpy(p, PATH_FS);
    FsDirEntryType t;
    if (R_SUCCEEDED(fsFsGetEntryType(fs, p, &t))) out("      GetEntryType: %s", t == FsDirEntryType_File ? "archivo" : "carpeta");
}

// ---------- A: 5 trozos pequeños hechos a mano ----------
static void quick_test(void) {
    out("== Prueba rapida: 5 trozos de 1 MiB + marca ==");
    rm_test();
    const u32 PART = 1024 * 1024;
    static u8 buf[1024 * 1024];
    check(mkdir(PATH_SD, 0777) == 0, "crear la carpeta prueba-serpiente.nup");
    for (int i = 0; i < 5; i++) {
        char pp[256];
        snprintf(pp, sizeof(pp), "%s/%02d", PATH_SD, i);
        memset(buf, 'A' + i, PART);
        FILE *f = fopen(pp, "wb");
        int w = f ? (int)fwrite(buf, 1, PART, f) : 0;
        if (f) fclose(f);
        if (w != (int)PART) { check(0, "escribir un trozo"); return; }
    }
    out("  5 trozos escritos (00..04, letras A..E)");
    Result rc = fsdevSetConcatenationFileAttribute(PATH_SD);
    out("  poner la marca (bit de archivo): 0x%X", rc);
    check(R_SUCCEEDED(rc), "la consola acepta poner la marca");
    report_stat(5ULL * PART);
    FILE *f = fopen(PATH_SD, "rb");
    check(f != NULL, "abrir como archivo");
    if (f) {
        int c0 = fgetc(f);
        out("      primer byte: '%c' (esperado 'A')", c0 > 0 ? c0 : '?');
        check(c0 == 'A', "leer el principio del primer trozo");
        fclose(f);
    }
    out("  (Con trozos de 1 MiB solo se comprueba que lo reconoce; el sistema");
    out("   espera trozos de ~4 GB para leer bien el resto. Para eso: prueba X.)");
    rm_test();
}

// ---------- X: archivo partido creado por el propio sistema ----------
static void full_test(void) {
    const u64 size = 4 * DIV + 1024 * 1024;   // 5 trozos: 4 llenos + 1 MiB
    out("== Prueba completa: archivo de %.2f GB creado por el sistema ==", size / 1073741824.0);
    struct statvfs vs;
    u64 free_b = statvfs("sdmc:/", &vs) == 0 ? (u64)vs.f_bavail * vs.f_frsize : 0;
    out("  libre en la micro: %.2f GB", free_b / 1073741824.0);
    if (free_b < size + 64ULL * 1024 * 1024) { check(0, "hay espacio suficiente (hace falta ~17,2 GB)"); return; }
    rm_test();
    FsFileSystem *fs = fsdevGetDeviceFileSystem("sdmc");
    char p[FS_MAX_PATH] = {0};
    strcpy(p, PATH_FS);
    Result rc = fsFsCreateFile(fs, p, 0, FsCreateOption_BigFile);
    out("  crear archivo partido (BigFile): 0x%X", rc);
    check(R_SUCCEEDED(rc), "la consola crea archivos partidos");
    if (R_FAILED(rc)) return;
    FsFile file;
    rc = fsFsOpenFile(fs, p, FsOpenMode_Read | FsOpenMode_Write | FsOpenMode_Append, &file);
    check(R_SUCCEEDED(rc), "abrirlo");
    if (R_FAILED(rc)) { rm_test(); return; }
    out("  ampliando a %.2f GB (puede tardar unos minutos)...", size / 1073741824.0);
    u64 t0 = armTicksToNs(armGetSystemTick());
    rc = fsFileSetSize(&file, size);
    out("  SetSize: 0x%X en %llu s", rc, (unsigned long long)((armTicksToNs(armGetSystemTick()) - t0) / 1000000000ULL));
    check(R_SUCCEEDED(rc), "ampliar el archivo");
    if (R_SUCCEEDED(rc)) {
        // marca de 8 bytes justo antes y justo después de cada frontera entre trozos
        int marks_ok = 1;
        for (int k = 1; k <= 4; k++) {
            u64 at[2] = {k * DIV - 8, k * DIV};
            for (int j = 0; j < 2; j++) {
                u64 v = 0x5345525045000000ULL | (k << 8) | j;   // "SERPE" + frontera + lado
                if (R_FAILED(fsFileWrite(&file, at[j], &v, 8, FsWriteOption_None))) marks_ok = 0;
            }
        }
        fsFileFlush(&file);
        check(marks_ok, "escribir marcas en las 4 fronteras");
        int read_ok = 1;
        for (int k = 1; k <= 4; k++) {
            u64 at[2] = {k * DIV - 8, k * DIV};
            for (int j = 0; j < 2; j++) {
                u64 v = 0, want = 0x5345525045000000ULL | (k << 8) | j;
                u64 got = 0;
                if (R_FAILED(fsFileRead(&file, at[j], &v, 8, FsReadOption_None, &got)) || got != 8 || v != want) read_ok = 0;
            }
        }
        check(read_ok, "releer las marcas en el sitio correcto");
    }
    fsFileClose(&file);
    report_stat(size);
    int parts = count_parts();
    out("      trozos dentro de la carpeta: %d", parts);
    check(parts == 5, "el sistema lo guarda en 5 trozos");
    rm_test();
    out("  archivo de prueba borrado");
}

int main(int argc, char **argv) {
    consoleInit(NULL);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    g_log = fopen("sdmc:/switch/splittest.log", "w");
    out("splittest - archivos partidos en %s (firmware %u.%u.%u)",
#ifdef __SWITCH2__
        "Switch 2",
#else
        "Switch",
#endif
        HOSVER_MAJOR(hosversionGet()), HOSVER_MINOR(hosversionGet()), HOSVER_MICRO(hosversionGet()));
    out("A = prueba rapida (5 x 1 MiB)   X = prueba completa (5 trozos, ~17,2 GB)   + = salir");
    out("");
    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 k = padGetButtonsDown(&pad);
        if (k & HidNpadButton_Plus) break;
        if (k & (HidNpadButton_A | HidNpadButton_X)) {
            g_ok = g_fail = 0;
            if (k & HidNpadButton_A) quick_test();
            else full_test();
            out("Resultado: %d bien, %d mal. %s", g_ok, g_fail,
                g_fail ? "La consola NO trata bien los archivos partidos." : "La consola SI lee los archivos partidos.");
            out("(Guardado en sdmc:/switch/splittest.log)   A / X = repetir   + = salir");
            out("");
        }
        consoleUpdate(NULL);
    }
    if (g_log) fclose(g_log);
    consoleExit(NULL);
    return 0;
}
