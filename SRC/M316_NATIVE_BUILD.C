#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "command_internal.h"
#include "llm_internal.h"
#include "M289_BUILD_PROFILE.H"
#include "M289_NATIVE_BUILD.H"
#include "OVMS_STATUS.H"

#define M316_PHASE_MAX 2U
#define M316_CAPTURE_MAX 12288U
#define M316_LINE_MAX 2048U
#define M316_FIELD_MAX 512U

static unsigned long m316_raw_status[M316_PHASE_MAX];
static char m316_raw_output[M316_PHASE_MAX][M316_CAPTURE_MAX];
static unsigned int m316_raw_count;

static int m316_exec_proxy(agent_state *state,
                           const char *command,
                           char *output,
                           size_t output_size,
                           unsigned long *status_out);
static int m316_proc_proxy(agent_state *state,
                           const char *procedure_path,
                           char *output,
                           size_t output_size,
                           unsigned long *status_out);

#define command_dcl_exec m316_exec_proxy
#define command_dcl_exec_procedure m316_proc_proxy
#define m289_build_source m316_build_legacy
#define m289_command_allowed m316_guard_legacy
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "command_internal.h"
#include "llm_internal.h"
#include "M289_BUILD_PROFILE.H"
#include "M289_NATIVE_BUILD.H"

#define M289_STAGE_OUTPUT_MAX 12288U
#define M289_STATUS_TEXT_MAX 128U
#define M289_PROFILE_FILE_MAX 128U

static const char *m289_profile_names[] = {
    "MACRO32",
    "FORTRAN",
    "COBOL",
    "PASCAL",
    "CXX",
    "PYTHON",
    "PERL",
    "JAVA",
    "DCL",
    "BASIC",
    NULL
};

static int m289_equal_ci(const char *left, const char *right)
{
    unsigned char a;
    unsigned char b;

    if (left == NULL || right == NULL) {
        return 0;
    }

    while (*left != '\0' && *right != '\0') {
        a = (unsigned char)toupper((unsigned char)*left++);
        b = (unsigned char)toupper((unsigned char)*right++);
        if (a != b) {
            return 0;
        }
    }

    return *left == '\0' && *right == '\0';
}

static int m289_starts_command(const char *command, const char *prefix)
{
    size_t length;

    if (command == NULL || prefix == NULL) {
        return 0;
    }

    length = strlen(prefix);
    return strncmp(command, prefix, length) == 0 &&
           (command[length] == '\0' ||
            command[length] == ' ' ||
            command[length] == '\t');
}

static int m289_suffix_ci(const char *text, const char *suffix)
{
    size_t text_length;
    size_t suffix_length;
    size_t index;

    if (text == NULL || suffix == NULL) {
        return 0;
    }
    text_length = strlen(text);
    suffix_length = strlen(suffix);
    if (suffix_length == 0U || suffix_length > text_length) {
        return 0;
    }
    text += text_length - suffix_length;
    for (index = 0U; index < suffix_length; ++index) {
        if (toupper((unsigned char)text[index]) !=
            toupper((unsigned char)suffix[index])) {
            return 0;
        }
    }
    return 1;
}

int m289_command_allowed(const char *command,
                         int phase,
                         const char *language)
{
    const unsigned char *cursor;
    int verb_ok;
    int language_ok;
    int interpreted;
    int compile_only;
    int procedure;

    if (command == NULL || *command == '\0' ||
        language == NULL || *language == '\0') {
        return 0;
    }

    language_ok = m289_equal_ci(language, "MACRO32") ||
                  m289_equal_ci(language, "FORTRAN") ||
                  m289_equal_ci(language, "COBOL") ||
                  m289_equal_ci(language, "PASCAL") ||
                  m289_equal_ci(language, "CXX") ||
                  m289_equal_ci(language, "PYTHON") ||
                  m289_equal_ci(language, "PERL") ||
                  m289_equal_ci(language, "JAVA") ||
                  m289_equal_ci(language, "DCL") ||
                  m289_equal_ci(language, "BASIC");
    if (!language_ok) {
        return 0;
    }

    interpreted = m289_equal_ci(language, "PYTHON") ||
                  m289_equal_ci(language, "PERL");
    compile_only = m289_equal_ci(language, "JAVA");
    procedure = m289_equal_ci(language, "DCL");
    verb_ok = 0;
    if (phase == M289_BUILD_COMPILE && !interpreted && !procedure) {
        if (m289_equal_ci(language, "MACRO32")) {
            verb_ok = m289_starts_command(command, "MACRO/MIGRATION");
        } else if (m289_equal_ci(language, "FORTRAN")) {
            verb_ok = m289_starts_command(command, "FORTRAN");
        } else if (m289_equal_ci(language, "COBOL")) {
            verb_ok = m289_starts_command(command, "COBOL");
        } else if (m289_equal_ci(language, "PASCAL")) {
            verb_ok = m289_starts_command(command, "PASCAL");
        } else if (m289_equal_ci(language, "CXX")) {
            verb_ok = m289_starts_command(command, "CXX");
        } else if (m289_equal_ci(language, "JAVA")) {
            verb_ok = m289_starts_command(command, "JAVAC");
        } else if (m289_equal_ci(language, "BASIC")) {
            verb_ok = m289_starts_command(command, "BASIC");
        }
    } else if (phase == M289_BUILD_LINK &&
               !interpreted && !compile_only && !procedure) {
        verb_ok = m289_starts_command(command, "LINK");
    } else if (phase == M289_BUILD_RUN && interpreted) {
        if (m289_equal_ci(language, "PYTHON")) {
            verb_ok = m289_starts_command(command, "PYTHON");
        } else if (m289_equal_ci(language, "PERL")) {
            verb_ok = m289_starts_command(command, "PERL");
        }
    } else if (phase == M289_BUILD_RUN && procedure) {
        verb_ok = m289_suffix_ci(command, ".COM") &&
                  strchr(command, ' ') == NULL &&
                  strchr(command, '\t') == NULL;
    }

    if (!verb_ok) {
        return 0;
    }

    cursor = (const unsigned char *)command;
    while (*cursor != (unsigned char)'\0') {
        if (*cursor < 32U || *cursor == 127U ||
            *cursor == (unsigned char)'@' ||
            *cursor == (unsigned char)'|' ||
            *cursor == (unsigned char)'&' ||
            *cursor == (unsigned char)'\'' ||
            *cursor == (unsigned char)'"' ||
            *cursor == (unsigned char)'!' ||
            *cursor == (unsigned char)'<' ||
            *cursor == (unsigned char)'>' ||
            *cursor == (unsigned char)';' ||
            *cursor == (unsigned char)':') {
            return 0;
        }
        ++cursor;
    }

    return 1;
}

static int m289_append(char *output,
                       size_t output_size,
                       const char *text)
{
    size_t used;
    size_t length;

    if (output == NULL || output_size == 0U || text == NULL) {
        return 0;
    }

    used = strlen(output);
    length = strlen(text);
    if (used + length >= output_size) {
        return 0;
    }

    (void)memcpy(output + used, text, length + 1U);
    return 1;
}

static int m289_append_status(char *output,
                              size_t output_size,
                              const char *label,
                              unsigned long status)
{
    char line[M289_STATUS_TEXT_MAX];
    int written;

    written = snprintf(line, sizeof(line),
                       "%s%%X%08lX (%s)\n",
                       label,
                       status,
                       (status & 1UL) != 0UL ? "success" : "failure");
    if (written < 0 || (size_t)written >= sizeof(line)) {
        return 0;
    }

    return m289_append(output, output_size, line);
}

static int m289_profile_name_ok(const char *name,
                                const m289_build_profile *profile,
                                char *error,
                                size_t error_size)
{
    if (name != NULL && profile != NULL &&
        m289_equal_ci(name, profile->language)) {
        return 1;
    }

    if (error != NULL && error_size > 0U) {
        (void)snprintf(error, error_size,
                       "Build profile language does not match profile name.");
    }
    return 0;
}

static int m289_load_named_profile(const char *name,
                                   m289_build_profile *profile,
                                   char *error,
                                   size_t error_size)
{
    char path[M289_PROFILE_FILE_MAX];
    int written;

    if (name == NULL || *name == '\0' || profile == NULL) {
        return 0;
    }

    written = snprintf(path, sizeof(path), "[.LANGUAGE]%s.BUILD", name);
    if (written >= 0 && (size_t)written < sizeof(path) &&
        m289_profile_load(path, profile, error, error_size)) {
        return m289_profile_name_ok(name, profile, error, error_size);
    }

    written = snprintf(path, sizeof(path), "LANGUAGE/%s.BUILD", name);
    if (written < 0 || (size_t)written >= sizeof(path) ||
        !m289_profile_load(path, profile, error, error_size)) {
        return 0;
    }

    return m289_profile_name_ok(name, profile, error, error_size);
}

static int m289_resolve_profile(const char *source,
                                m289_build_profile *profile,
                                char *compile_command,
                                size_t compile_size,
                                char *link_command,
                                size_t link_size,
                                char *run_command,
                                size_t run_size,
                                char *error,
                                size_t error_size)
{
    m289_build_profile candidate;
    char load_error[M289_PROFILE_ERROR_MAX];
    char command_error[M289_PROFILE_ERROR_MAX];
    unsigned int index;
    int resolved;

    if (error != NULL && error_size > 0U) {
        error[0] = '\0';
    }
    compile_command[0] = '\0';
    link_command[0] = '\0';
    run_command[0] = '\0';

    for (index = 0U; m289_profile_names[index] != NULL; ++index) {
        load_error[0] = '\0';
        if (!m289_load_named_profile(m289_profile_names[index],
                                     &candidate,
                                     load_error,
                                     sizeof(load_error))) {
            continue;
        }

        command_error[0] = '\0';
        resolved = 0;
        if (m289_equal_ci(candidate.kind, "compiled")) {
            resolved = m289_profile_commands(&candidate, source,
                                              compile_command, compile_size,
                                              link_command, link_size,
                                              command_error,
                                              sizeof(command_error));
            if (resolved) {
                run_command[0] = '\0';
            }
        } else if (m289_equal_ci(candidate.kind, "compile_only")) {
            resolved = m289_profile_compile_command(&candidate, source,
                                                    compile_command,
                                                    compile_size,
                                                    command_error,
                                                    sizeof(command_error));
            if (resolved) {
                link_command[0] = '\0';
                run_command[0] = '\0';
            }
        } else if (m289_equal_ci(candidate.kind, "interpreted") ||
                   m289_equal_ci(candidate.kind, "procedure")) {
            resolved = m289_profile_run_command(&candidate, source,
                                                run_command, run_size,
                                                command_error,
                                                sizeof(command_error));
            if (resolved) {
                compile_command[0] = '\0';
                link_command[0] = '\0';
            }
        }
        if (resolved) {
            *profile = candidate;
            return 1;
        }
    }

    if (error != NULL && error_size > 0U) {
        (void)snprintf(error, error_size,
                       "No native profile accepts source extension.");
    }
    return 0;
}

static char *m289_make_error(const char *message,
                             const char *detail)
{
    char *result;
    size_t size;

    if (message == NULL) {
        message = "M289 native source build failed.";
    }
    if (detail == NULL) {
        detail = "";
    }

    size = strlen(message) + strlen(detail) + 4U;
    result = (char *)malloc(size);
    if (result == NULL) {
        return NULL;
    }

    (void)strcpy(result, message);
    if (*detail != '\0') {
        (void)strcat(result, ": ");
        (void)strcat(result, detail);
    }
    (void)strcat(result, "\n");
    return result;
}

static int m289_append_header(char *result,
                              const char *language,
                              const char *source)
{
    return m289_append(result, M289_NATIVE_RESULT_MAX,
                       "M289 native source build\n") &&
           m289_append(result, M289_NATIVE_RESULT_MAX, "Language: ") &&
           m289_append(result, M289_NATIVE_RESULT_MAX, language) &&
           m289_append(result, M289_NATIVE_RESULT_MAX, "\n") &&
           m289_append(result, M289_NATIVE_RESULT_MAX, "Source: ") &&
           m289_append(result, M289_NATIVE_RESULT_MAX, source) &&
           m289_append(result, M289_NATIVE_RESULT_MAX, "\n");
}

static char *m289_run_interpreted(agent_state *state,
                                  const m289_build_profile *profile,
                                  const char *source,
                                  const char *run_command,
                                  unsigned long *status_out)
{
    char run_output[M289_STAGE_OUTPUT_MAX];
    char *result;
    unsigned long run_status;
    int executed;

    if (!m289_command_allowed(run_command, M289_BUILD_RUN,
                              profile->language)) {
        return m289_make_error("M289 native source build refused",
                               "resolved command failed execution guard");
    }

    result = (char *)malloc(M289_NATIVE_RESULT_MAX);
    if (result == NULL) {
        return NULL;
    }
    result[0] = '\0';
    if (!m289_append_header(result, profile->language, source) ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, "Run command: ") ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, run_command) ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, "\n")) {
        free(result);
        return NULL;
    }

    run_output[0] = '\0';
    run_status = 0UL;
    executed = command_dcl_exec(state, run_command,
                                run_output, sizeof(run_output),
                                &run_status);
    if (!executed) {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          "Run execution refused or unavailable.\n");
        if (run_output[0] != '\0') {
            (void)m289_append(result, M289_NATIVE_RESULT_MAX, run_output);
        }
        *status_out = 0UL;
        return result;
    }

    (void)m289_append_status(result, M289_NATIVE_RESULT_MAX,
                             "Run status: ", run_status);
    if (run_output[0] != '\0') {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX, "Run output:\n");
        (void)m289_append(result, M289_NATIVE_RESULT_MAX, run_output);
        if (run_output[strlen(run_output) - 1U] != '\n') {
            (void)m289_append(result, M289_NATIVE_RESULT_MAX, "\n");
        }
    }

    *status_out = run_status;
    (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                      (run_status & 1UL) != 0UL ?
                          "Result: success\n" :
                          "Result: failure\n");
    return result;
}

static char *m289_run_procedure(agent_state *state,
                                const m289_build_profile *profile,
                                const char *source,
                                const char *procedure_path,
                                unsigned long *status_out)
{
    char procedure_output[M289_STAGE_OUTPUT_MAX];
    char display[M289_PROFILE_CMD_MAX + 2U];
    char *result;
    unsigned long procedure_status;
    int executed;
    int written;

    if (!m289_command_allowed(procedure_path, M289_BUILD_RUN,
                              profile->language)) {
        return m289_make_error("M289 native source build refused",
                               "resolved procedure failed execution guard");
    }

    written = snprintf(display, sizeof(display), "@%s", procedure_path);
    if (written < 0 || (size_t)written >= sizeof(display)) {
        return m289_make_error("M289 native source build refused",
                               "resolved procedure display is too long");
    }

    result = (char *)malloc(M289_NATIVE_RESULT_MAX);
    if (result == NULL) {
        return NULL;
    }
    result[0] = '\0';
    if (!m289_append_header(result, profile->language, source) ||
        !m289_append(result, M289_NATIVE_RESULT_MAX,
                     "Procedure command: ") ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, display) ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, "\n")) {
        free(result);
        return NULL;
    }

    procedure_output[0] = '\0';
    procedure_status = 0UL;
    executed = command_dcl_exec_procedure(state, procedure_path,
                                          procedure_output,
                                          sizeof(procedure_output),
                                          &procedure_status);
    if (!executed) {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          "Procedure execution refused or unavailable.\n");
        if (procedure_output[0] != '\0') {
            (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                              procedure_output);
        }
        *status_out = 0UL;
        return result;
    }

    (void)m289_append_status(result, M289_NATIVE_RESULT_MAX,
                             "Procedure status: ", procedure_status);
    if (procedure_output[0] != '\0') {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          "Procedure output:\n");
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          procedure_output);
        if (procedure_output[strlen(procedure_output) - 1U] != '\n') {
            (void)m289_append(result, M289_NATIVE_RESULT_MAX, "\n");
        }
    }

    *status_out = procedure_status;
    (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                      (procedure_status & 1UL) != 0UL ?
                          "Result: success\n" :
                          "Result: failure\n");
    return result;
}

static char *m289_compile_only(agent_state *state,
                               const m289_build_profile *profile,
                               const char *source,
                               const char *compile_command,
                               unsigned long *status_out)
{
    char compile_output[M289_STAGE_OUTPUT_MAX];
    char *result;
    unsigned long compile_status;
    int executed;

    if (!m289_command_allowed(compile_command, M289_BUILD_COMPILE,
                              profile->language)) {
        return m289_make_error("M289 native source build refused",
                               "resolved command failed execution guard");
    }

    result = (char *)malloc(M289_NATIVE_RESULT_MAX);
    if (result == NULL) {
        return NULL;
    }
    result[0] = '\0';
    if (!m289_append_header(result, profile->language, source) ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, "Compile command: ") ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, compile_command) ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, "\n")) {
        free(result);
        return NULL;
    }

    compile_output[0] = '\0';
    compile_status = 0UL;
    executed = command_dcl_exec(state, compile_command,
                                compile_output, sizeof(compile_output),
                                &compile_status);
    if (!executed) {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          "Compile execution refused or unavailable.\n");
        if (compile_output[0] != '\0') {
            (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                              compile_output);
        }
        *status_out = 0UL;
        return result;
    }

    (void)m289_append_status(result, M289_NATIVE_RESULT_MAX,
                             "Compile status: ", compile_status);
    if (compile_output[0] != '\0') {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          "Compile output:\n");
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          compile_output);
        if (compile_output[strlen(compile_output) - 1U] != '\n') {
            (void)m289_append(result, M289_NATIVE_RESULT_MAX, "\n");
        }
    }

    *status_out = compile_status;
    (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                      (compile_status & 1UL) != 0UL ?
                          "Result: success\n" :
                          "Result: failure\n");
    return result;
}

char *m289_build_source(agent_state *state,
                        const char *source,
                        unsigned long *status_out)
{
    m289_build_profile profile;
    char compile_command[M289_PROFILE_CMD_MAX];
    char link_command[M289_PROFILE_CMD_MAX];
    char run_command[M289_PROFILE_CMD_MAX];
    char compile_output[M289_STAGE_OUTPUT_MAX];
    char link_output[M289_STAGE_OUTPUT_MAX];
    char error[M289_PROFILE_ERROR_MAX];
    char *result;
    unsigned long compile_status;
    unsigned long link_status;
    int executed;

    if (status_out != NULL) {
        *status_out = 0UL;
    }

    if (state == NULL || source == NULL || *source == '\0' ||
        status_out == NULL) {
        return m289_make_error("M289 native source build refused",
                               "invalid arguments");
    }

    if (!llm_path_is_safe(source)) {
        return m289_make_error("M289 native source build refused",
                               "unsafe project-relative source path");
    }

    if (!m289_resolve_profile(source, &profile,
                              compile_command, sizeof(compile_command),
                              link_command, sizeof(link_command),
                              run_command, sizeof(run_command),
                              error, sizeof(error))) {
        return m289_make_error("Unable to resolve native build profile",
                               error);
    }

    if (m289_equal_ci(profile.kind, "interpreted")) {
        return m289_run_interpreted(state, &profile, source,
                                    run_command, status_out);
    }
    if (m289_equal_ci(profile.kind, "procedure")) {
        return m289_run_procedure(state, &profile, source,
                                  run_command, status_out);
    }
    if (m289_equal_ci(profile.kind, "compile_only")) {
        return m289_compile_only(state, &profile, source,
                                 compile_command, status_out);
    }
    if (!m289_equal_ci(profile.kind, "compiled")) {
        return m289_make_error("M289 native source build refused",
                               "unsupported profile kind");
    }

    if (!m289_command_allowed(compile_command, M289_BUILD_COMPILE,
                              profile.language) ||
        !m289_command_allowed(link_command, M289_BUILD_LINK,
                              profile.language)) {
        return m289_make_error("M289 native source build refused",
                               "resolved command failed execution guard");
    }

    result = (char *)malloc(M289_NATIVE_RESULT_MAX);
    if (result == NULL) {
        return NULL;
    }
    result[0] = '\0';

    if (!m289_append_header(result, profile.language, source) ||
        !m289_append(result, M289_NATIVE_RESULT_MAX,
                     "Compile command: ") ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, compile_command) ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, "\n")) {
        free(result);
        return NULL;
    }

    compile_output[0] = '\0';
    compile_status = 0UL;
    executed = command_dcl_exec(state,
                                compile_command,
                                compile_output,
                                sizeof(compile_output),
                                &compile_status);
    if (!executed) {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          "Compile execution refused or unavailable.\n");
        if (compile_output[0] != '\0') {
            (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                              compile_output);
        }
        *status_out = 0UL;
        return result;
    }

    (void)m289_append_status(result, M289_NATIVE_RESULT_MAX,
                             "Compile status: ", compile_status);
    if (compile_output[0] != '\0') {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          "Compile output:\n");
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          compile_output);
        if (compile_output[strlen(compile_output) - 1U] != '\n') {
            (void)m289_append(result, M289_NATIVE_RESULT_MAX, "\n");
        }
    }

    if ((compile_status & 1UL) == 0UL) {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          "Link: not run because compile failed.\n");
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          "Result: failure\n");
        *status_out = compile_status;
        return result;
    }

    if (!m289_append(result, M289_NATIVE_RESULT_MAX,
                     "Link command: ") ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, link_command) ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, "\n")) {
        free(result);
        return NULL;
    }

    link_output[0] = '\0';
    link_status = 0UL;
    executed = command_dcl_exec(state,
                                link_command,
                                link_output,
                                sizeof(link_output),
                                &link_status);
    if (!executed) {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          "Link execution refused or unavailable.\n");
        if (link_output[0] != '\0') {
            (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                              link_output);
        }
        *status_out = 0UL;
        return result;
    }

    (void)m289_append_status(result, M289_NATIVE_RESULT_MAX,
                             "Link status: ", link_status);
    if (link_output[0] != '\0') {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          "Link output:\n");
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          link_output);
        if (link_output[strlen(link_output) - 1U] != '\n') {
            (void)m289_append(result, M289_NATIVE_RESULT_MAX, "\n");
        }
    }

    *status_out = link_status;
    (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                      (link_status & 1UL) != 0UL ?
                          "Result: success\n" :
                          "Result: failure\n");
    return result;
}
#undef m289_command_allowed
#undef m289_build_source
#undef command_dcl_exec_procedure
#undef command_dcl_exec

typedef struct m316_diag {
    char facility[32];
    char severity[16];
    char ident[64];
    char message[M316_FIELD_MAX];
    char file[M316_FIELD_MAX];
    char raw[M316_LINE_MAX];
    unsigned int line;
    unsigned int column;
    int valid;
} m316_diag;

static void m316_capture_reset(void)
{
    unsigned int index;

    m316_raw_count = 0U;
    for (index = 0U; index < M316_PHASE_MAX; ++index) {
        m316_raw_status[index] = 0UL;
        m316_raw_output[index][0] = '\0';
    }
}

static void m316_capture_store(const char *output, unsigned long status)
{
    unsigned int index;

    if (m316_raw_count >= M316_PHASE_MAX) {
        return;
    }
    index = m316_raw_count++;
    m316_raw_status[index] = status;
    if (output != NULL) {
        (void)strncpy(m316_raw_output[index], output, M316_CAPTURE_MAX - 1U);
        m316_raw_output[index][M316_CAPTURE_MAX - 1U] = '\0';
    }
}

static int m316_exec_proxy(agent_state *state,
                           const char *command,
                           char *output,
                           size_t output_size,
                           unsigned long *status_out)
{
    unsigned long raw_status;
    int executed;

    raw_status = 0UL;
    executed = command_dcl_exec(state, command, output, output_size,
                                &raw_status);
    if (executed) {
        m316_capture_store(output, raw_status);
        *status_out = ovms_status_success(raw_status) ? 1UL : 2UL;
    } else if (status_out != NULL) {
        *status_out = raw_status;
    }
    return executed;
}

static int m316_proc_proxy(agent_state *state,
                           const char *procedure_path,
                           char *output,
                           size_t output_size,
                           unsigned long *status_out)
{
    unsigned long raw_status;
    int executed;

    raw_status = 0UL;
    executed = command_dcl_exec_procedure(state, procedure_path,
                                          output, output_size,
                                          &raw_status);
    if (executed) {
        m316_capture_store(output, raw_status);
        *status_out = ovms_status_success(raw_status) ? 1UL : 2UL;
    } else if (status_out != NULL) {
        *status_out = raw_status;
    }
    return executed;
}

static int m316_suffix_ci(const char *text, const char *suffix)
{
    size_t text_length;
    size_t suffix_length;
    size_t index;

    if (text == NULL || suffix == NULL) {
        return 0;
    }
    text_length = strlen(text);
    suffix_length = strlen(suffix);
    if (suffix_length == 0U || suffix_length > text_length) {
        return 0;
    }
    text += text_length - suffix_length;
    for (index = 0U; index < suffix_length; ++index) {
        if (toupper((unsigned char)text[index]) !=
            toupper((unsigned char)suffix[index])) {
            return 0;
        }
    }
    return 1;
}

static int m316_starts(const char *command, const char *prefix)
{
    size_t length;

    if (command == NULL || prefix == NULL) {
        return 0;
    }
    length = strlen(prefix);
    return strncmp(command, prefix, length) == 0 &&
           (command[length] == '\0' || command[length] == ' ' ||
            command[length] == '\t');
}

static int m316_safe_chars(const char *command)
{
    const unsigned char *cursor;

    if (command == NULL || *command == '\0') {
        return 0;
    }
    cursor = (const unsigned char *)command;
    while (*cursor != (unsigned char)'\0') {
        if (*cursor < 32U || *cursor == 127U ||
            *cursor == (unsigned char)'@' ||
            *cursor == (unsigned char)'|' ||
            *cursor == (unsigned char)'&' ||
            *cursor == (unsigned char)'\'' ||
            *cursor == (unsigned char)'"' ||
            *cursor == (unsigned char)'!' ||
            *cursor == (unsigned char)'<' ||
            *cursor == (unsigned char)'>' ||
            *cursor == (unsigned char)';' ||
            *cursor == (unsigned char)':') {
            return 0;
        }
        ++cursor;
    }
    return 1;
}

int m289_command_allowed(const char *command,
                         int phase,
                         const char *language)
{
    if (language != NULL && m289_equal_ci(language, "C")) {
        if (!m316_safe_chars(command)) {
            return 0;
        }
        if (phase == M289_BUILD_COMPILE) {
            return m316_starts(command, "CC");
        }
        if (phase == M289_BUILD_LINK) {
            return m316_starts(command, "LINK");
        }
        return 0;
    }
    return m316_guard_legacy(command, phase, language);
}

static int m316_copy_range(char *destination,
                           size_t destination_size,
                           const char *start,
                           const char *end)
{
    size_t length;

    if (destination == NULL || destination_size == 0U ||
        start == NULL || end == NULL || end < start) {
        return 0;
    }
    length = (size_t)(end - start);
    if (length == 0U || length >= destination_size) {
        return 0;
    }
    (void)memcpy(destination, start, length);
    destination[length] = '\0';
    return 1;
}

static char *m316_trim(char *text)
{
    char *end;

    if (text == NULL) {
        return NULL;
    }
    while (*text == ' ' || *text == '\t') {
        ++text;
    }
    end = text + strlen(text);
    while (end > text &&
           (end[-1] == ' ' || end[-1] == '\t' ||
            end[-1] == '\r' || end[-1] == '\n')) {
        --end;
    }
    *end = '\0';
    return text;
}

static int m316_digits(const char *start, const char *end,
                       unsigned int *value_out)
{
    unsigned long value;
    const char *cursor;

    if (start == NULL || end == NULL || end <= start || value_out == NULL) {
        return 0;
    }
    value = 0UL;
    for (cursor = start; cursor < end; ++cursor) {
        if (*cursor < '0' || *cursor > '9') {
            return 0;
        }
        value = value * 10UL + (unsigned long)(*cursor - '0');
        if (value > 2147483647UL) {
            return 0;
        }
    }
    *value_out = (unsigned int)value;
    return 1;
}

static const char *m316_prev_colon(const char *start, const char *before)
{
    const char *cursor;

    if (start == NULL || before == NULL || before <= start) {
        return NULL;
    }
    cursor = before;
    while (cursor > start) {
        --cursor;
        if (*cursor == ':') {
            return cursor;
        }
    }
    return NULL;
}

static int m316_embedded_location(char *message, m316_diag *diag)
{
    static const char *markers[] = {
        ": fatal error: ", ": error: ", ": warning: ", ": note: ", NULL
    };
    const char *marker;
    const char *column_colon;
    const char *line_colon;
    const char *message_start;
    size_t message_length;
    unsigned int index;
    unsigned int line_value;
    unsigned int column_value;

    if (message == NULL || diag == NULL) {
        return 0;
    }
    marker = NULL;
    for (index = 0U; markers[index] != NULL; ++index) {
        marker = strstr(message, markers[index]);
        if (marker != NULL) {
            break;
        }
    }
    if (marker == NULL) {
        return 0;
    }
    column_colon = m316_prev_colon(message, marker);
    if (column_colon == NULL ||
        !m316_digits(column_colon + 1, marker, &column_value)) {
        return 0;
    }
    line_colon = m316_prev_colon(message, column_colon);
    if (line_colon == NULL ||
        !m316_digits(line_colon + 1, column_colon, &line_value)) {
        return 0;
    }
    if (!m316_copy_range(diag->file, sizeof(diag->file),
                         message, line_colon)) {
        return 0;
    }
    diag->line = line_value;
    diag->column = column_value;
    message_start = marker + strlen(markers[index]);
    message_length = strlen(message_start);
    if (message_length >= sizeof(diag->message)) {
        message_length = sizeof(diag->message) - 1U;
    }
    (void)memmove(diag->message, message_start, message_length);
    diag->message[message_length] = '\0';
    return 1;
}

static void m316_plain_init(m316_diag *diag,
                            const char *facility,
                            const char *severity,
                            const char *ident,
                            const char *raw)
{
    if (diag == NULL) {
        return;
    }
    (void)memset(diag, 0, sizeof(*diag));
    (void)strncpy(diag->facility, facility, sizeof(diag->facility) - 1U);
    (void)strncpy(diag->severity, severity, sizeof(diag->severity) - 1U);
    (void)strncpy(diag->ident, ident, sizeof(diag->ident) - 1U);
    if (raw != NULL) {
        (void)strncpy(diag->raw, raw, sizeof(diag->raw) - 1U);
    }
    diag->valid = 1;
}

static int m316_parse_java(const char *line, m316_diag *diag)
{
    const char *marker;
    const char *line_colon;
    unsigned int line_value;

    if (line == NULL || diag == NULL) {
        return 0;
    }
    marker = strstr(line, ": error: ");
    if (marker == NULL) {
        return 0;
    }
    line_colon = m316_prev_colon(line, marker);
    if (line_colon == NULL ||
        !m316_digits(line_colon + 1, marker, &line_value)) {
        return 0;
    }
    m316_plain_init(diag, "JAVAC", "E", "ERROR", line);
    if (!m316_copy_range(diag->file, sizeof(diag->file), line, line_colon)) {
        return 0;
    }
    diag->line = line_value;
    (void)strncpy(diag->message, marker + strlen(": error: "),
                  sizeof(diag->message) - 1U);
    diag->message[sizeof(diag->message) - 1U] = '\0';
    return 1;
}

static int m316_parse_perl(const char *line, m316_diag *diag)
{
    const char *prefix;
    const char *line_marker;
    const char *comma;
    unsigned int line_value;

    if (line == NULL || diag == NULL) {
        return 0;
    }
    prefix = "syntax error at ";
    if (strncmp(line, prefix, strlen(prefix)) != 0) {
        return 0;
    }
    line_marker = strstr(line + strlen(prefix), " line ");
    if (line_marker == NULL) {
        return 0;
    }
    comma = strchr(line_marker + strlen(" line "), ',');
    if (comma == NULL ||
        !m316_digits(line_marker + strlen(" line "), comma, &line_value)) {
        return 0;
    }
    m316_plain_init(diag, "PERL", "E", "SYNTAX", line);
    if (!m316_copy_range(diag->file, sizeof(diag->file),
                         line + strlen(prefix), line_marker)) {
        return 0;
    }
    diag->line = line_value;
    (void)strncpy(diag->message, line, sizeof(diag->message) - 1U);
    diag->message[sizeof(diag->message) - 1U] = '\0';
    return 1;
}

static int m316_parse_py_file(const char *line, m316_diag *diag)
{
    const char *prefix;
    const char *quote;
    const char *line_marker;
    const char *end;
    unsigned int line_value;

    if (line == NULL || diag == NULL) {
        return 0;
    }
    prefix = "File \"";
    if (strncmp(line, prefix, strlen(prefix)) != 0) {
        return 0;
    }
    quote = strchr(line + strlen(prefix), '"');
    if (quote == NULL) {
        return 0;
    }
    line_marker = strstr(quote, ", line ");
    if (line_marker == NULL) {
        return 0;
    }
    end = line_marker + strlen(", line ");
    if (!m316_digits(end, line + strlen(line), &line_value)) {
        return 0;
    }
    m316_plain_init(diag, "PYTHON", "E", "SYNTAX", line);
    if (!m316_copy_range(diag->file, sizeof(diag->file),
                         line + strlen(prefix), quote)) {
        return 0;
    }
    diag->line = line_value;
    return 1;
}

static int m316_parse_facility(const char *line, m316_diag *diag)
{
    const char *first;
    const char *second;
    const char *comma;
    char message[M316_FIELD_MAX];
    char *trimmed;

    if (line == NULL || diag == NULL || line[0] != '%') {
        return 0;
    }
    first = strchr(line + 1, '-');
    if (first == NULL) {
        return 0;
    }
    second = strchr(first + 1, '-');
    comma = second != NULL ? strchr(second + 1, ',') : NULL;
    if (second == NULL || comma == NULL ||
        !m316_copy_range(diag->facility, sizeof(diag->facility),
                         line + 1, first) ||
        !m316_copy_range(diag->severity, sizeof(diag->severity),
                         first + 1, second) ||
        !m316_copy_range(diag->ident, sizeof(diag->ident),
                         second + 1, comma)) {
        return 0;
    }
    (void)strncpy(message, comma + 1, sizeof(message) - 1U);
    message[sizeof(message) - 1U] = '\0';
    trimmed = m316_trim(message);
    (void)strncpy(diag->message, trimmed, sizeof(diag->message) - 1U);
    diag->message[sizeof(diag->message) - 1U] = '\0';
    (void)strncpy(diag->raw, line, sizeof(diag->raw) - 1U);
    diag->raw[sizeof(diag->raw) - 1U] = '\0';
    diag->file[0] = '\0';
    diag->line = 0U;
    diag->column = 0U;
    diag->valid = 1;
    (void)m316_embedded_location(diag->message, diag);
    return 1;
}

static int m316_parse_location(const char *line, m316_diag *diag)
{
    const char *prefix;
    const char *file_marker;
    const char *file_start;
    const char *end;
    unsigned int line_value;

    if (line == NULL || diag == NULL || !diag->valid) {
        return 0;
    }
    prefix = strstr(line, "at line number ");
    if (prefix == NULL) {
        return 0;
    }
    prefix += strlen("at line number ");
    file_marker = strstr(prefix, " in file ");
    if (file_marker == NULL ||
        !m316_digits(prefix, file_marker, &line_value)) {
        return 0;
    }
    file_start = file_marker + strlen(" in file ");
    while (*file_start == ' ' || *file_start == '\t') {
        ++file_start;
    }
    end = file_start + strlen(file_start);
    while (end > file_start &&
           (end[-1] == '\r' || end[-1] == '\n' ||
            end[-1] == ' ' || end[-1] == '\t')) {
        --end;
    }
    if (!m316_copy_range(diag->file, sizeof(diag->file),
                         file_start, end)) {
        return 0;
    }
    diag->line = line_value;
    return 1;
}

static int m316_append_diag(char *result,
                            const char *language,
                            const char *phase,
                            const char *source,
                            const m316_diag *diag)
{
    char line[1536];
    const char *file;
    int written;

    if (result == NULL || language == NULL || phase == NULL ||
        source == NULL || diag == NULL || !diag->valid) {
        return 0;
    }
    file = diag->file[0] != '\0' ? diag->file : source;
    written = snprintf(line, sizeof(line),
                       "Normalized diagnostic: language=%s phase=%s severity=%s facility=%s id=%s file=%s line=%u column=%u message=%s\n",
                       language, phase, diag->severity, diag->facility,
                       diag->ident, file, diag->line, diag->column,
                       diag->message);
    if (written < 0 || (size_t)written >= sizeof(line)) {
        return 0;
    }
    return m289_append(result, M289_NATIVE_RESULT_MAX, line);
}

static void m316_normalize_output(char *result,
                                  const char *language,
                                  const char *phase,
                                  const char *source,
                                  const char *output)
{
    const char *cursor;
    const char *next;
    char line[M316_LINE_MAX];
    size_t length;
    char *text;
    m316_diag pending;

    if (result == NULL || language == NULL || phase == NULL ||
        source == NULL || output == NULL || *output == '\0') {
        return;
    }
    (void)memset(&pending, 0, sizeof(pending));
    cursor = output;
    while (*cursor != '\0') {
        next = strchr(cursor, '\n');
        length = next != NULL ? (size_t)(next - cursor) : strlen(cursor);
        if (length >= sizeof(line)) {
            length = sizeof(line) - 1U;
        }
        (void)memcpy(line, cursor, length);
        line[length] = '\0';
        text = m316_trim(line);

        if (m289_equal_ci(language, "JAVA")) {
            m316_diag plain;
            if (m316_parse_java(text, &plain)) {
                if (pending.valid) {
                    (void)m316_append_diag(result, language, phase,
                                           source, &pending);
                    (void)memset(&pending, 0, sizeof(pending));
                }
                (void)m316_append_diag(result, language, phase, source, &plain);
            }
        } else if (m289_equal_ci(language, "PERL")) {
            m316_diag plain;
            if (m316_parse_perl(text, &plain)) {
                if (pending.valid) {
                    (void)m316_append_diag(result, language, phase,
                                           source, &pending);
                    (void)memset(&pending, 0, sizeof(pending));
                }
                (void)m316_append_diag(result, language, phase, source, &plain);
            }
        } else if (m289_equal_ci(language, "PYTHON")) {
            m316_diag plain;
            if (m316_parse_py_file(text, &plain)) {
                if (pending.valid) {
                    (void)m316_append_diag(result, language, phase,
                                           source, &pending);
                }
                pending = plain;
            } else if (pending.valid &&
                       strncmp(text, "SyntaxError: ", 13U) == 0) {
                (void)strncpy(pending.message, text + 13,
                              sizeof(pending.message) - 1U);
                pending.message[sizeof(pending.message) - 1U] = '\0';
                (void)m316_append_diag(result, language, phase,
                                       source, &pending);
                (void)memset(&pending, 0, sizeof(pending));
            }
        }

        if (*text == '%') {
            m316_diag current;
            (void)memset(&current, 0, sizeof(current));
            if (m316_parse_facility(text, &current)) {
                if (pending.valid && strcmp(pending.raw, current.raw) == 0) {
                    /* Duplicate SYS$OUTPUT/SYS$ERROR copy: keep one pending. */
                } else {
                    if (pending.valid) {
                        (void)m316_append_diag(result, language, phase,
                                               source, &pending);
                    }
                    pending = current;
                    if (pending.line != 0U || pending.column != 0U) {
                        (void)m316_append_diag(result, language, phase,
                                               source, &pending);
                        (void)memset(&pending, 0, sizeof(pending));
                    }
                }
            }
        } else if (pending.valid && m316_parse_location(text, &pending)) {
            (void)m316_append_diag(result, language, phase, source, &pending);
            (void)memset(&pending, 0, sizeof(pending));
        }

        if (next == NULL) {
            break;
        }
        cursor = next + 1;
    }
    if (pending.valid) {
        (void)m316_append_diag(result, language, phase, source, &pending);
    }
}

static void m316_patch_status(char *result,
                              const char *label,
                              unsigned long raw_status)
{
    char *position;
    char hex[9];
    int written;

    if (result == NULL || label == NULL) {
        return;
    }
    position = strstr(result, label);
    if (position == NULL) {
        return;
    }
    position = strstr(position + strlen(label), "%X");
    if (position == NULL || strlen(position) < 10U) {
        return;
    }
    written = snprintf(hex, sizeof(hex), "%08lX", raw_status);
    if (written == 8) {
        (void)memcpy(position + 2, hex, 8U);
    }
}

static void m316_patch_legacy(char *result,
                              const char *language,
                              const char *source,
                              unsigned long *status_out)
{
    if (result == NULL || status_out == NULL || m316_raw_count == 0U) {
        return;
    }
    if (strstr(result, "Compile status: ") != NULL) {
        m316_patch_status(result, "Compile status: ", m316_raw_status[0]);
        m316_normalize_output(result, language, "compile", source,
                              m316_raw_output[0]);
        if (m316_raw_count > 1U) {
            m316_patch_status(result, "Link status: ", m316_raw_status[1]);
            m316_normalize_output(result, language, "link", source,
                                  m316_raw_output[1]);
        }
    } else if (strstr(result, "Run status: ") != NULL) {
        m316_patch_status(result, "Run status: ", m316_raw_status[0]);
        m316_normalize_output(result, language, "run", source,
                              m316_raw_output[0]);
    } else if (strstr(result, "Procedure status: ") != NULL) {
        m316_patch_status(result, "Procedure status: ", m316_raw_status[0]);
        m316_normalize_output(result, language, "procedure", source,
                              m316_raw_output[0]);
    }
    *status_out = m316_raw_status[m316_raw_count - 1U];
}

static int m316_append_raw_status(char *result,
                                  const char *label,
                                  unsigned long status)
{
    char line[128];
    int written;

    written = snprintf(line, sizeof(line), "%s%%X%08lX (%s)\n",
                       label, status,
                       ovms_status_success(status) ? "success" : "failure");
    if (written < 0 || (size_t)written >= sizeof(line)) {
        return 0;
    }
    return m289_append(result, M289_NATIVE_RESULT_MAX, line);
}

static char *m316_build_c(agent_state *state,
                          const char *source,
                          unsigned long *status_out)
{
    m289_build_profile profile;
    char compile_command[M289_PROFILE_CMD_MAX];
    char link_command[M289_PROFILE_CMD_MAX];
    char error[M289_PROFILE_ERROR_MAX];
    char compile_output[M316_CAPTURE_MAX];
    char link_output[M316_CAPTURE_MAX];
    char *result;
    unsigned long compile_status;
    unsigned long link_status;
    int executed;

    if (!m289_load_named_profile("C", &profile, error, sizeof(error)) ||
        !m289_profile_commands(&profile, source,
                               compile_command, sizeof(compile_command),
                               link_command, sizeof(link_command),
                               error, sizeof(error))) {
        return m289_make_error("Unable to resolve native build profile", error);
    }
    if (!m289_command_allowed(compile_command, M289_BUILD_COMPILE, "C") ||
        !m289_command_allowed(link_command, M289_BUILD_LINK, "C")) {
        return m289_make_error("M316 native C build refused",
                               "resolved command failed execution guard");
    }
    result = (char *)malloc(M289_NATIVE_RESULT_MAX);
    if (result == NULL) {
        return NULL;
    }
    result[0] = '\0';
    if (!m289_append_header(result, "C", source) ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, "Compile command: ") ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, compile_command) ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, "\n")) {
        free(result);
        return NULL;
    }
    compile_output[0] = '\0';
    compile_status = 0UL;
    executed = command_dcl_exec(state, compile_command,
                                compile_output, sizeof(compile_output),
                                &compile_status);
    if (!executed) {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          "Compile execution refused or unavailable.\n");
        if (compile_output[0] != '\0') {
            (void)m289_append(result, M289_NATIVE_RESULT_MAX, compile_output);
        }
        *status_out = compile_status;
        return result;
    }
    (void)m316_append_raw_status(result, "Compile status: ", compile_status);
    if (compile_output[0] != '\0') {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX, "Compile output:\n");
        (void)m289_append(result, M289_NATIVE_RESULT_MAX, compile_output);
        if (compile_output[strlen(compile_output) - 1U] != '\n') {
            (void)m289_append(result, M289_NATIVE_RESULT_MAX, "\n");
        }
    }
    m316_normalize_output(result, "C", "compile", source, compile_output);
    if (!ovms_status_success(compile_status)) {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          "Link: not run because compile failed.\n");
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          "Result: failure\n");
        *status_out = compile_status;
        return result;
    }
    if (!m289_append(result, M289_NATIVE_RESULT_MAX, "Link command: ") ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, link_command) ||
        !m289_append(result, M289_NATIVE_RESULT_MAX, "\n")) {
        free(result);
        return NULL;
    }
    link_output[0] = '\0';
    link_status = 0UL;
    executed = command_dcl_exec(state, link_command,
                                link_output, sizeof(link_output),
                                &link_status);
    if (!executed) {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                          "Link execution refused or unavailable.\n");
        if (link_output[0] != '\0') {
            (void)m289_append(result, M289_NATIVE_RESULT_MAX, link_output);
        }
        *status_out = link_status;
        return result;
    }
    (void)m316_append_raw_status(result, "Link status: ", link_status);
    if (link_output[0] != '\0') {
        (void)m289_append(result, M289_NATIVE_RESULT_MAX, "Link output:\n");
        (void)m289_append(result, M289_NATIVE_RESULT_MAX, link_output);
        if (link_output[strlen(link_output) - 1U] != '\n') {
            (void)m289_append(result, M289_NATIVE_RESULT_MAX, "\n");
        }
    }
    m316_normalize_output(result, "C", "link", source, link_output);
    *status_out = link_status;
    (void)m289_append(result, M289_NATIVE_RESULT_MAX,
                      ovms_status_success(link_status) ?
                          "Result: success\n" : "Result: failure\n");
    return result;
}

char *m289_build_source(agent_state *state,
                        const char *source,
                        unsigned long *status_out)
{
    char *result;
    char language[32];
    char *marker;
    char *end;
    size_t length;

    if (source != NULL && m316_suffix_ci(source, ".C")) {
        if (state == NULL || status_out == NULL || !llm_path_is_safe(source)) {
            return m289_make_error("M316 native C build refused",
                                   "invalid or unsafe source path");
        }
        return m316_build_c(state, source, status_out);
    }
    m316_capture_reset();
    result = m316_build_legacy(state, source, status_out);
    if (result == NULL || source == NULL || status_out == NULL) {
        return result;
    }
    language[0] = '\0';
    marker = strstr(result, "Language: ");
    if (marker != NULL) {
        marker += strlen("Language: ");
        end = strchr(marker, '\n');
        if (end != NULL) {
            length = (size_t)(end - marker);
            if (length > 0U && length < sizeof(language)) {
                (void)memcpy(language, marker, length);
                language[length] = '\0';
            }
        }
    }
    if (language[0] == '\0') {
        (void)strcpy(language, "UNKNOWN");
    }
    m316_patch_legacy(result, language, source, status_out);
    return result;
}
