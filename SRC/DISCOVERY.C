/*
 * M317/M318 shared discovery layer.
 *
 * Agent definitions live in AGENTS/, skills in SKILLS/<name>/SKILL.MD, and
 * user commands in COMMANDS/. The project directory is scanned first, then
 * the user root; project definitions replace user definitions with the same
 * name. Files use an optional "---" front matter block with key: value or
 * key=value lines.
 */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "DISCOVERY.H"

#define DISC_MAX 16U
#define DISC_FILE_MAX 12288U
#define DISC_DIAG_MAX 512U
#define DISC_SCAN_MAX 256U

static discovery_agent disc_agents[DISC_MAX];
static size_t disc_agent_count;
static discovery_skill disc_skills[DISC_MAX];
static size_t disc_skill_count;
static discovery_command disc_commands[DISC_MAX];
static size_t disc_command_count;

static char disc_diag[DISC_DIAG_MAX];
static char disc_text[DISC_FILE_MAX + 1U];
static char disc_test_project[DISCOVERY_PATH_MAX];
static char disc_test_user[DISCOVERY_PATH_MAX];
static int disc_loaded;

static void disc_copy(char *output, size_t output_size, const char *text)
{
    if (output == NULL || output_size == 0U) {
        return;
    }

    if (text == NULL) {
        output[0] = '\0';
        return;
    }

    (void)strncpy(output, text, output_size - 1U);
    output[output_size - 1U] = '\0';
}

static int disc_upper(int ch)
{
    return toupper((unsigned char)ch);
}

static int disc_eq_ci(const char *left, const char *right)
{
    if (left == NULL || right == NULL) {
        return 0;
    }

    while (*left != '\0' && *right != '\0') {
        if (disc_upper(*left) != disc_upper(*right)) {
            return 0;
        }
        ++left;
        ++right;
    }

    return *left == '\0' && *right == '\0';
}

static void disc_diag_set(const char *path,
                          unsigned long line,
                          const char *reason)
{
    if (disc_diag[0] != '\0') {
        size_t used = strlen(disc_diag);
        if (used + 3U < sizeof(disc_diag)) {
            (void)strcat(disc_diag, "\n");
        } else {
            return;
        }
    }

    (void)snprintf(
        disc_diag + strlen(disc_diag),
        sizeof(disc_diag) - strlen(disc_diag),
        "%s(%lu): %s",
        path != NULL ? path : "discovery",
        line,
        reason
    );
}

static void disc_trim(char *text)
{
    char *start;
    size_t length;

    if (text == NULL) {
        return;
    }

    start = text;
    while (*start != '\0' && isspace((unsigned char)*start)) {
        ++start;
    }

    if (start != text) {
        (void)memmove(text, start, strlen(start) + 1U);
    }

    length = strlen(text);
    while (length > 0U &&
           isspace((unsigned char)text[length - 1U])) {
        text[--length] = '\0';
    }
}

static int disc_name_ok(const char *name)
{
    const unsigned char *scan;

    if (name == NULL || *name == '\0' ||
        strlen(name) >= DISCOVERY_NAME_MAX) {
        return 0;
    }

    if (name[0] == '.' || strstr(name, "..") != NULL) {
        return 0;
    }

    scan = (const unsigned char *)name;
    while (*scan != '\0') {
        if (!isalnum(*scan) &&
            *scan != '_' && *scan != '-' && *scan != '.') {
            return 0;
        }
        ++scan;
    }

    return 1;
}

static void disc_strip_version(char *name)
{
    char *semicolon;
    size_t length;

    if (name == NULL) {
        return;
    }

    semicolon = strchr(name, ';');
    if (semicolon != NULL) {
        *semicolon = '\0';
    }

    length = strlen(name);
    if (length > 4U && disc_eq_ci(name + length - 4U, ".DIR")) {
        name[length - 4U] = '\0';
    }
}

static void disc_stem(char *output, size_t output_size, const char *name)
{
    size_t length;

    disc_copy(output, output_size, name);
    length = strlen(output);
    if (length > 3U && disc_eq_ci(output + length - 3U, ".MD")) {
        output[length - 3U] = '\0';
    }
}

static int disc_has_md(const char *name)
{
    size_t length;

    length = strlen(name);
    return length > 3U && disc_eq_ci(name + length - 3U, ".MD");
}

static int disc_join(const char *directory,
                     const char *name,
                     char *output,
                     size_t output_size)
{
    size_t length;
    char last;
    int written;

    if (directory == NULL || name == NULL ||
        output == NULL || output_size == 0U) {
        return 0;
    }

    length = strlen(directory);
    if (strcmp(directory, ".") == 0) {
        written = snprintf(output, output_size, "%s", name);
        return written >= 0 && (size_t)written < output_size;
    }
    last = length > 0U ? directory[length - 1U] : '\0';

    if (last == ':' || last == ']' || last == '>' ||
        last == '/' || last == '\\') {
        written = snprintf(output, output_size, "%s%s", directory, name);
    } else {
        written = snprintf(output, output_size, "%s/%s", directory, name);
    }

    return written >= 0 && (size_t)written < output_size;
}

static const char *disc_project_root(void)
{
    return disc_test_project[0] != '\0' ? disc_test_project : ".";
}

static int disc_user_path(const char *sub, char *output, size_t output_size)
{
    if (disc_test_user[0] != '\0') {
        return disc_join(disc_test_user, sub, output, output_size);
    }

    if (strcmp(sub, "AGENTS") == 0) {
        disc_copy(output, output_size, "SYS$LOGIN:[AGENTS]");
        return 1;
    }
    if (strcmp(sub, "SKILLS") == 0) {
        disc_copy(output, output_size, "SYS$LOGIN:[SKILLS]");
        return 1;
    }
    if (strcmp(sub, "COMMANDS") == 0) {
        disc_copy(output, output_size, "SYS$LOGIN:[COMMANDS]");
        return 1;
    }

    return 0;
}

static int disc_read(const char *path)
{
    FILE *file;
    struct stat info;
    size_t got;

    if (stat(path, &info) != 0 || info.st_size < 0 ||
        (size_t)info.st_size > DISC_FILE_MAX) {
        return 0;
    }

    file = fopen(path, "rb");
    if (file == NULL) {
        return 0;
    }

    got = fread(disc_text, 1U, DISC_FILE_MAX, file);
    if (ferror(file)) {
        (void)fclose(file);
        return 0;
    }
    (void)fclose(file);
    disc_text[got] = '\0';
    return 1;
}

static void disc_line_bounds(const char *text,
                             size_t start,
                             size_t *line_end,
                             size_t *next_start)
{
    size_t index;

    index = start;
    while (text[index] != '\0' && text[index] != '\n') {
        ++index;
    }

    *line_end = index;
    *next_start = text[index] == '\n' ? index + 1U : index;

    while (*line_end > start &&
           text[*line_end - 1U] == '\r') {
        --(*line_end);
    }
}

static int disc_line_is(const char *text,
                        size_t start,
                        size_t end,
                        const char *want)
{
    size_t length = end - start;
    size_t index;

    if (length != strlen(want)) {
        return 0;
    }

    for (index = 0U; index < length; ++index) {
        if (text[start + index] != want[index]) {
            return 0;
        }
    }

    return 1;
}

/*
 * Split a document into optional front matter and body. Returns 1 when the
 * body is usable.
 */
static int disc_split(const char *text,
                      char *front,
                      size_t front_size,
                      char *body,
                      size_t body_size,
                      unsigned long *front_line)
{
    size_t start;
    size_t end;
    size_t next;
    size_t body_start;

    if (front == NULL || front_size == 0U ||
        body == NULL || body_size == 0U) {
        return 0;
    }

    front[0] = '\0';
    body[0] = '\0';

    start = 0U;
    *front_line = 1UL;

    while (text[start] == '\r' || text[start] == '\n') {
        ++start;
        ++(*front_line);
    }

    disc_line_bounds(text, start, &end, &next);
    if (!disc_line_is(text, start, end, "---")) {
        disc_copy(body, body_size, text + start);
        return 1;
    }

    start = next;
    *front_line += 1UL;
    body_start = start;
    while (text[start] != '\0') {
        disc_line_bounds(text, start, &end, &next);
        if (disc_line_is(text, start, end, "---")) {
            size_t front_bytes = start > body_start ?
                start - body_start : 0U;
            if (front_bytes + 1U > front_size) {
                return 0;
            }
            (void)memcpy(front, text + body_start, front_bytes);
            front[front_bytes] = '\0';
            disc_copy(body, body_size, text + next);
            return 1;
        }
        start = next;
        ++(*front_line);
    }

    /* No closing delimiter: reject rather than guess. */
    return 0;
}

static int disc_param(const char *front,
                      const char *key,
                      char *output,
                      size_t output_size)
{
    const char *scan;
    size_t key_length;

    if (front == NULL || key == NULL ||
        output == NULL || output_size == 0U) {
        return 0;
    }

    key_length = strlen(key);
    scan = front;

    while (*scan != '\0') {
        const char *line_end;
        const char *equals;
        const char *name_start;
        const char *value_start;
        size_t name_length;

        line_end = strchr(scan, '\n');
        if (line_end == NULL) {
            line_end = scan + strlen(scan);
        }

        name_start = scan;
        while (name_start < line_end &&
               (*name_start == ' ' || *name_start == '\t')) {
            ++name_start;
        }

        equals = name_start;
        while (equals < line_end && *equals != ':' && *equals != '=') {
            ++equals;
        }

        if (equals < line_end) {
            name_length = (size_t)(equals - name_start);
            while (name_length > 0U &&
                   (name_start[name_length - 1U] == ' ' ||
                    name_start[name_length - 1U] == '\t')) {
                --name_length;
            }

            if (name_length == key_length &&
                strncmp(name_start, key, key_length) == 0) {
                value_start = equals + 1;
                while (value_start < line_end &&
                       (*value_start == ' ' || *value_start == '\t')) {
                    ++value_start;
                }

                {
                    size_t length = (size_t)(line_end - value_start);
                    while (length > 0U &&
                           (value_start[length - 1U] == ' ' ||
                            value_start[length - 1U] == '\t')) {
                        --length;
                    }
                    if (length + 1U > output_size) {
                        return 0;
                    }
                    (void)memcpy(output, value_start, length);
                    output[length] = '\0';
                    return 1;
                }
            }
        }

        scan = *line_end == '\n' ? line_end + 1 : line_end;
    }

    return 0;
}

static void disc_body_clean(char *body)
{
    size_t length;

    disc_trim(body);
    length = strlen(body);
    while (length > 0U &&
           (body[length - 1U] == '\n' ||
            body[length - 1U] == '\r')) {
        body[--length] = '\0';
    }
}

static size_t disc_agent_slot(const char *name)
{
    size_t index;

    for (index = 0U; index < disc_agent_count; ++index) {
        if (disc_eq_ci(disc_agents[index].name, name)) {
            return index;
        }
    }

    if (disc_agent_count >= DISC_MAX) {
        return DISC_MAX;
    }

    return disc_agent_count++;
}

static void disc_add_agent(const char *path,
                           const char *default_name,
                           unsigned long line_base)
{
    char front[DISC_FILE_MAX];
    char body[DISCOVERY_BODY_MAX];
    char name[DISCOVERY_NAME_MAX];
    char description[DISCOVERY_DESC_MAX];
    char tools[DISCOVERY_TOOLS_MAX];
    char approval[16];
    char value[DISCOVERY_DESC_MAX];
    unsigned long front_line;
    size_t slot;

    if (!disc_read(path)) {
        disc_diag_set(path, 0UL, "unreadable or oversized definition");
        return;
    }

    if (!disc_split(disc_text, front, sizeof(front), body, sizeof(body),
                    &front_line)) {
        disc_diag_set(path, line_base, "invalid front matter");
        return;
    }

    disc_copy(name, sizeof(name), default_name);
    if (disc_param(front, "name", value, sizeof(value))) {
        disc_copy(name, sizeof(name), value);
    }
    if (!disc_name_ok(name)) {
        disc_diag_set(path, front_line, "invalid agent name");
        return;
    }

    disc_copy(description, sizeof(description), "");
    (void)disc_param(front, "description", description,
                     sizeof(description));
    disc_copy(tools, sizeof(tools), "");
    (void)disc_param(front, "tools", tools, sizeof(tools));
    disc_copy(approval, sizeof(approval), "read-only");
    if (disc_param(front, "approval", value, sizeof(value)) &&
        *value != '\0') {
        disc_copy(approval, sizeof(approval), value);
    }

    disc_body_clean(body);

    slot = disc_agent_slot(name);
    if (slot >= DISC_MAX) {
        disc_diag_set(path, front_line, "agent table full");
        return;
    }

    disc_copy(disc_agents[slot].name, sizeof(disc_agents[slot].name), name);
    disc_copy(disc_agents[slot].description,
              sizeof(disc_agents[slot].description), description);
    disc_copy(disc_agents[slot].instructions,
              sizeof(disc_agents[slot].instructions), body);
    disc_copy(disc_agents[slot].tools,
              sizeof(disc_agents[slot].tools), tools);
    disc_copy(disc_agents[slot].approval,
              sizeof(disc_agents[slot].approval), approval);
}

static size_t disc_skill_slot(const char *name)
{
    size_t index;

    for (index = 0U; index < disc_skill_count; ++index) {
        if (disc_eq_ci(disc_skills[index].name, name)) {
            return index;
        }
    }

    if (disc_skill_count >= DISC_MAX) {
        return DISC_MAX;
    }

    return disc_skill_count++;
}

static void disc_add_skill(const char *path, const char *default_name)
{
    char front[DISC_FILE_MAX];
    char body[DISCOVERY_BODY_MAX];
    char name[DISCOVERY_NAME_MAX];
    char description[DISCOVERY_DESC_MAX];
    char value[DISCOVERY_DESC_MAX];
    unsigned long front_line;
    size_t slot;

    if (!disc_read(path)) {
        disc_diag_set(path, 0UL, "unreadable or oversized skill");
        return;
    }

    if (!disc_split(disc_text, front, sizeof(front), body, sizeof(body),
                    &front_line)) {
        disc_diag_set(path, 0UL, "invalid skill front matter");
        return;
    }

    disc_copy(name, sizeof(name), default_name);
    if (disc_param(front, "name", value, sizeof(value))) {
        disc_copy(name, sizeof(name), value);
    }
    if (!disc_name_ok(name)) {
        disc_diag_set(path, front_line, "invalid skill name");
        return;
    }

    disc_copy(description, sizeof(description), "");
    (void)disc_param(front, "description", description,
                     sizeof(description));

    slot = disc_skill_slot(name);
    if (slot >= DISC_MAX) {
        disc_diag_set(path, front_line, "skill table full");
        return;
    }

    disc_copy(disc_skills[slot].name, sizeof(disc_skills[slot].name), name);
    disc_copy(disc_skills[slot].description,
              sizeof(disc_skills[slot].description), description);
    disc_copy(disc_skills[slot].path,
              sizeof(disc_skills[slot].path), path);
}

static size_t disc_command_slot(const char *name)
{
    size_t index;

    for (index = 0U; index < disc_command_count; ++index) {
        if (disc_eq_ci(disc_commands[index].name, name)) {
            return index;
        }
    }

    if (disc_command_count >= DISC_MAX) {
        return DISC_MAX;
    }

    return disc_command_count++;
}

static void disc_add_command(const char *path, const char *default_name)
{
    char front[DISC_FILE_MAX];
    char body[DISCOVERY_BODY_MAX];
    char name[DISCOVERY_NAME_MAX];
    char description[DISCOVERY_DESC_MAX];
    char agent[DISCOVERY_NAME_MAX];
    char value[DISCOVERY_DESC_MAX];
    unsigned long front_line;
    size_t slot;

    if (!disc_read(path)) {
        disc_diag_set(path, 0UL, "unreadable or oversized command");
        return;
    }

    if (!disc_split(disc_text, front, sizeof(front), body, sizeof(body),
                    &front_line)) {
        disc_diag_set(path, 0UL, "invalid command front matter");
        return;
    }

    disc_copy(name, sizeof(name), default_name);
    if (disc_param(front, "name", value, sizeof(value))) {
        disc_copy(name, sizeof(name), value);
    }
    if (!disc_name_ok(name)) {
        disc_diag_set(path, front_line, "invalid command name");
        return;
    }

    disc_copy(description, sizeof(description), "");
    (void)disc_param(front, "description", description,
                     sizeof(description));
    disc_copy(agent, sizeof(agent), "");
    (void)disc_param(front, "agent", agent, sizeof(agent));

    slot = disc_command_slot(name);
    if (slot >= DISC_MAX) {
        disc_diag_set(path, front_line, "command table full");
        return;
    }

    disc_copy(disc_commands[slot].name,
              sizeof(disc_commands[slot].name), name);
    disc_copy(disc_commands[slot].description,
              sizeof(disc_commands[slot].description), description);
    disc_copy(disc_commands[slot].agent,
              sizeof(disc_commands[slot].agent), agent);
    disc_copy(disc_commands[slot].path,
              sizeof(disc_commands[slot].path), path);
}

static int disc_is_directory(const char *path)
{
    DIR *directory;

    directory = opendir(path);
    if (directory == NULL) {
        return 0;
    }

    (void)closedir(directory);
    return 1;
}

static void disc_scan_agents(const char *root)
{
    char directory[DISCOVERY_PATH_MAX];
    DIR *dir;
    struct dirent *entry;
    unsigned int scanned;

    if (!disc_join(root, "AGENTS", directory, sizeof(directory))) {
        return;
    }

    dir = opendir(directory);
    if (dir == NULL) {
        return;
    }

    scanned = 0U;
    while ((entry = readdir(dir)) != NULL && scanned < DISC_SCAN_MAX) {
        char name[DISCOVERY_PATH_MAX];
        char stem[DISCOVERY_NAME_MAX];
        char path[DISCOVERY_PATH_MAX];

        ++scanned;
        if (strcmp(entry->d_name, ".") == 0 ||
            strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        disc_copy(name, sizeof(name), entry->d_name);
        disc_strip_version(name);
        if (!disc_has_md(name)) {
            continue;
        }

        disc_stem(stem, sizeof(stem), name);
        if (!disc_name_ok(stem)) {
            continue;
        }
        if (!disc_join(directory, name, path, sizeof(path))) {
            continue;
        }
        if (disc_is_directory(path)) {
            continue;
        }

        disc_add_agent(path, stem, 1UL);
    }

    (void)closedir(dir);
}

static void disc_scan_skills(const char *root)
{
    char directory[DISCOVERY_PATH_MAX];
    DIR *dir;
    struct dirent *entry;
    unsigned int scanned;

    if (!disc_join(root, "SKILLS", directory, sizeof(directory))) {
        return;
    }

    dir = opendir(directory);
    if (dir == NULL) {
        return;
    }

    scanned = 0U;
    while ((entry = readdir(dir)) != NULL && scanned < DISC_SCAN_MAX) {
        char name[DISCOVERY_PATH_MAX];
        char child[DISCOVERY_PATH_MAX];
        char path[DISCOVERY_PATH_MAX];

        ++scanned;
        if (strcmp(entry->d_name, ".") == 0 ||
            strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        disc_copy(name, sizeof(name), entry->d_name);
        disc_strip_version(name);
        if (!disc_name_ok(name)) {
            continue;
        }
        if (!disc_join(directory, name, child, sizeof(child)) ||
            !disc_is_directory(child)) {
            continue;
        }
        if (!disc_join(child, "SKILL.MD", path, sizeof(path))) {
            continue;
        }
        disc_add_skill(path, name);
    }

    (void)closedir(dir);
}

static void disc_scan_commands(const char *root)
{
    char directory[DISCOVERY_PATH_MAX];
    DIR *dir;
    struct dirent *entry;
    unsigned int scanned;

    if (!disc_join(root, "COMMANDS", directory, sizeof(directory))) {
        return;
    }

    dir = opendir(directory);
    if (dir == NULL) {
        return;
    }

    scanned = 0U;
    while ((entry = readdir(dir)) != NULL && scanned < DISC_SCAN_MAX) {
        char name[DISCOVERY_PATH_MAX];
        char stem[DISCOVERY_NAME_MAX];
        char path[DISCOVERY_PATH_MAX];

        ++scanned;
        if (strcmp(entry->d_name, ".") == 0 ||
            strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        disc_copy(name, sizeof(name), entry->d_name);
        disc_strip_version(name);
        if (!disc_has_md(name)) {
            continue;
        }

        disc_stem(stem, sizeof(stem), name);
        if (!disc_name_ok(stem)) {
            continue;
        }
        if (!disc_join(directory, name, path, sizeof(path))) {
            continue;
        }
        if (disc_is_directory(path)) {
            continue;
        }

        disc_add_command(path, stem);
    }

    (void)closedir(dir);
}

static void disc_add_builtin(const char *name,
                             const char *description,
                             const char *instructions,
                             const char *tools)
{
    size_t slot;

    slot = disc_agent_slot(name);
    if (slot >= DISC_MAX) {
        return;
    }

    disc_copy(disc_agents[slot].name, sizeof(disc_agents[slot].name), name);
    disc_copy(disc_agents[slot].description,
              sizeof(disc_agents[slot].description), description);
    disc_copy(disc_agents[slot].instructions,
              sizeof(disc_agents[slot].instructions), instructions);
    disc_copy(disc_agents[slot].tools,
              sizeof(disc_agents[slot].tools), tools);
    disc_copy(disc_agents[slot].approval,
              sizeof(disc_agents[slot].approval), "read-only");
}

int discovery_reload(void)
{
    char user_root[DISCOVERY_PATH_MAX];
    const char *project_root;

    disc_diag[0] = '\0';
    disc_agent_count = 0U;
    disc_skill_count = 0U;
    disc_command_count = 0U;

    disc_add_builtin(
        "explore",
        "Read-only project exploration and evidence gathering.",
        "Explore the project with read-only tools. Report concrete file "
        "and line evidence. Do not propose or perform writes.",
        "list_directory,read_file,read_file_range,search_file,load_skill"
    );
    disc_add_builtin(
        "general",
        "General read-only analysis and review.",
        "Analyze the supplied task with read-only tools and return a "
        "bounded, evidence-based result. Do not perform writes.",
        "list_directory,read_file,read_file_range,search_file,load_skill"
    );

    project_root = disc_project_root();

    if (disc_user_path("AGENTS", user_root, sizeof(user_root))) {
        disc_scan_agents(user_root);
    }
    if (disc_user_path("SKILLS", user_root, sizeof(user_root))) {
        disc_scan_skills(user_root);
    }
    if (disc_user_path("COMMANDS", user_root, sizeof(user_root))) {
        disc_scan_commands(user_root);
    }

    disc_scan_agents(project_root);
    disc_scan_skills(project_root);
    disc_scan_commands(project_root);

    disc_loaded = 1;
    return 1;
}

static void disc_ensure(void)
{
    if (!disc_loaded) {
        (void)discovery_reload();
    }
}

const char *discovery_diagnostics(void)
{
    disc_ensure();
    return disc_diag;
}

const char *discovery_source(void)
{
    return disc_project_root();
}

size_t discovery_agent_count(void)
{
    disc_ensure();
    return disc_agent_count;
}

const discovery_agent *discovery_agent_get(size_t index)
{
    disc_ensure();
    if (index >= disc_agent_count) {
        return NULL;
    }
    return &disc_agents[index];
}

const discovery_agent *discovery_agent_find(const char *name)
{
    size_t index;

    disc_ensure();
    if (name == NULL || *name == '\0') {
        return NULL;
    }

    for (index = 0U; index < disc_agent_count; ++index) {
        if (disc_eq_ci(disc_agents[index].name, name)) {
            return &disc_agents[index];
        }
    }

    return NULL;
}

int discovery_agent_allows_tool(const discovery_agent *agent,
                                const char *tool)
{
    char list[DISCOVERY_TOOLS_MAX];
    char *token;

    if (agent == NULL || tool == NULL) {
        return 0;
    }

    if (agent->tools[0] == '\0') {
        return strcmp(tool, "subagent") != 0;
    }

    disc_copy(list, sizeof(list), agent->tools);
    token = strtok(list, ",; ");
    while (token != NULL) {
        if (disc_eq_ci(token, tool)) {
            return strcmp(tool, "subagent") != 0;
        }
        token = strtok(NULL, ",; ");
    }

    return 0;
}

size_t discovery_skill_count(void)
{
    disc_ensure();
    return disc_skill_count;
}

const discovery_skill *discovery_skill_get(size_t index)
{
    disc_ensure();
    if (index >= disc_skill_count) {
        return NULL;
    }
    return &disc_skills[index];
}

const discovery_skill *discovery_skill_find(const char *name)
{
    size_t index;

    disc_ensure();
    if (name == NULL || *name == '\0') {
        return NULL;
    }

    for (index = 0U; index < disc_skill_count; ++index) {
        if (disc_eq_ci(disc_skills[index].name, name)) {
            return &disc_skills[index];
        }
    }

    return NULL;
}

int discovery_skill_body(const char *name,
                         char *output,
                         size_t output_size)
{
    const discovery_skill *skill;
    char front[DISC_FILE_MAX];
    char body[DISCOVERY_BODY_MAX];
    unsigned long front_line;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    skill = discovery_skill_find(name);
    if (skill == NULL || !disc_read(skill->path)) {
        return 0;
    }

    if (!disc_split(disc_text, front, sizeof(front), body, sizeof(body),
                    &front_line)) {
        return 0;
    }

    disc_body_clean(body);
    disc_copy(output, output_size, body);
    return 1;
}

size_t discovery_command_count(void)
{
    disc_ensure();
    return disc_command_count;
}

const discovery_command *discovery_command_get(size_t index)
{
    disc_ensure();
    if (index >= disc_command_count) {
        return NULL;
    }
    return &disc_commands[index];
}

const discovery_command *discovery_command_find(const char *name)
{
    size_t index;

    disc_ensure();
    if (name == NULL || *name == '\0') {
        return NULL;
    }

    for (index = 0U; index < disc_command_count; ++index) {
        if (disc_eq_ci(disc_commands[index].name, name)) {
            return &disc_commands[index];
        }
    }

    return NULL;
}

static int disc_replace_arguments(const char *source,
                                  const char *arguments,
                                  char *output,
                                  size_t output_size)
{
    const char marker[] = "$ARGUMENTS";
    size_t used;
    size_t index;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    output[0] = '\0';
    used = 0U;
    index = 0U;

    while (source[index] != '\0') {
        if (strncmp(source + index, marker, sizeof(marker) - 1U) == 0) {
            const char *value = arguments != NULL ? arguments : "";
            size_t length = strlen(value);
            if (used + length + 1U > output_size) {
                return 0;
            }
            (void)memcpy(output + used, value, length);
            used += length;
            index += sizeof(marker) - 1U;
        } else {
            if (used + 2U > output_size) {
                return 0;
            }
            output[used++] = source[index++];
        }
    }

    output[used] = '\0';
    return 1;
}

int discovery_command_expand(const char *name,
                             const char *arguments,
                             char *output,
                             size_t output_size)
{
    const discovery_command *command;
    char front[DISC_FILE_MAX];
    char body[DISCOVERY_BODY_MAX];
    char expanded[DISCOVERY_BODY_MAX];
    unsigned long front_line;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    command = discovery_command_find(name);
    if (command == NULL || !disc_read(command->path)) {
        return 0;
    }

    if (!disc_split(disc_text, front, sizeof(front), body, sizeof(body),
                    &front_line)) {
        return 0;
    }

    disc_body_clean(body);
    if (!disc_replace_arguments(body, arguments,
                                expanded, sizeof(expanded))) {
        return 0;
    }

    if (command->agent[0] != '\0') {
        int written = snprintf(output, output_size,
                               "DELEGATE %s :: %s",
                               command->agent, expanded);
        return written >= 0 && (size_t)written < output_size;
    }

    disc_copy(output, output_size, expanded);
    return output[0] != '\0';
}

int discovery_prompt_text(char *output, size_t output_size)
{
    size_t index;
    size_t used;
    int written;

    if (output == NULL || output_size == 0U) {
        return 0;
    }

    disc_ensure();
    output[0] = '\0';
    used = 0U;

    if (disc_agent_count > 0U) {
        written = snprintf(output + used, output_size - used,
                           "\nAVAILABLE SUBAGENTS\n"
                           "Use the subagent tool with an agent name and a "
                           "bounded prompt.\n");
        if (written < 0 || (size_t)written >= output_size - used) {
            return 0;
        }
        used += (size_t)written;

        for (index = 0U; index < disc_agent_count; ++index) {
            written = snprintf(output + used, output_size - used,
                               "- %s: %s\n",
                               disc_agents[index].name,
                               disc_agents[index].description);
            if (written < 0 || (size_t)written >= output_size - used) {
                return 0;
            }
            used += (size_t)written;
        }
    }

    if (disc_skill_count > 0U) {
        written = snprintf(output + used, output_size - used,
                           "\nAVAILABLE SKILLS\n"
                           "Use the load_skill tool with a skill name before "
                           "applying it.\n");
        if (written < 0 || (size_t)written >= output_size - used) {
            return 0;
        }
        used += (size_t)written;

        for (index = 0U; index < disc_skill_count; ++index) {
            written = snprintf(output + used, output_size - used,
                               "- %s: %s\n",
                               disc_skills[index].name,
                               disc_skills[index].description);
            if (written < 0 || (size_t)written >= output_size - used) {
                return 0;
            }
            used += (size_t)written;
        }
    }

    return used > 0U;
}

void discovery_test_project(const char *path)
{
    if (path == NULL || *path == '\0') {
        disc_test_project[0] = '\0';
    } else {
        disc_copy(disc_test_project,
                  sizeof(disc_test_project), path);
    }
    disc_loaded = 0;
}

void discovery_test_user(const char *path)
{
    if (path == NULL || *path == '\0') {
        disc_test_user[0] = '\0';
    } else {
        disc_copy(disc_test_user,
                  sizeof(disc_test_user), path);
    }
    disc_loaded = 0;
}
