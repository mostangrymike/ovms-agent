/*
 * Plan persistence secret-value screening.
 *
 * Mentions of credential-related names are allowed because implementation
 * plans may legitimately quote source code, diagnostics, filenames, and
 * documentation. Reject only value-bearing credential forms.
 */

static int plan_ci_match(const char *text, const char *pattern)
{
    size_t index;

    if (text == NULL || pattern == NULL) {
        return 0;
    }

    for (index = 0U; pattern[index] != '\0'; ++index) {
        if (text[index] == '\0' ||
            toupper((unsigned char)text[index]) !=
                toupper((unsigned char)pattern[index])) {
            return 0;
        }
    }

    return 1;
}

static const char *plan_skip_space(const char *text)
{
    while (text != NULL &&
           (*text == ' ' || *text == '\t')) {
        ++text;
    }

    return text;
}

static int plan_bearer_value(const char *text)
{
    static const char marker[] = "AUTHORIZATION: BEARER";
    const char *position;
    size_t marker_length;

    marker_length = strlen(marker);
    position = text;

    while (position != NULL && *position != '\0') {
        if (plan_ci_match(position, marker)) {
            const char *value;

            value = plan_skip_space(position + marker_length);

            if (value != NULL &&
                *value != '\0' &&
                *value != '\n' &&
                *value != '\r' &&
                *value != '"' &&
                *value != '\'' &&
                *value != ',' &&
                *value != ';' &&
                *value != ')' &&
                *value != ']' &&
                *value != '}' &&
                *value != '\\') {
                return 1;
            }
        }

        ++position;
    }

    return 0;
}

static int plan_api_key_value(const char *text)
{
    static const char marker[] = "OPENAI_API_KEY";
    const char *position;
    size_t marker_length;

    marker_length = strlen(marker);
    position = text;

    while (position != NULL && *position != '\0') {
        if (plan_ci_match(position, marker)) {
            const char *value;

            value = plan_skip_space(position + marker_length);

            if (value != NULL &&
                (*value == '=' || *value == ':')) {
                ++value;
                value = plan_skip_space(value);

                if (value != NULL &&
                    (*value == '"' || *value == '\'')) {
                    ++value;
                }

                if (value != NULL &&
                    plan_ci_match(value, "SK-")) {
                    return 1;
                }
            }
        }

        ++position;
    }

    return 0;
}

static int plan_has_sensitive_text(const char *text)
{
    if (text == NULL) {
        return 1;
    }

    return plan_api_key_value(text) ||
           plan_bearer_value(text);
}

/* M279 flat-root plan-scope compatibility. */

static int m279_plan_ext_equal(const char *left,
                               const char *right)
{
    unsigned char a;
    unsigned char b;

    if (left == NULL || right == NULL) {
        return 0;
    }

    while (*left != '\0' && *right != '\0') {
        a = (unsigned char)*left++;
        b = (unsigned char)*right++;
        if (tolower(a) != tolower(b)) {
            return 0;
        }
    }

    return *left == '\0' && *right == '\0';
}

static int m279_plan_local_file(const char *candidate)
{
    static const char *extensions[] = {
        "c", "h", "com", "opt", "inc", "txt", "md",
        "cob", "mar", "mms", "dat", "json", "cld", NULL
    };
    const char *dot;
    const char **extension;

    if (candidate == NULL || *candidate == '\0') {
        return 0;
    }

    dot = strrchr(candidate, '.');
    if (dot == NULL || dot == candidate || dot[1] == '\0') {
        return 0;
    }

    for (extension = extensions; *extension != NULL; ++extension) {
        if (m279_plan_ext_equal(dot + 1, *extension)) {
            return 1;
        }
    }

    return 0;
}

static char *m279_plan_strchr(const char *text, int ch)
{
    char *match;

    match = strchr(text, ch);
    if (match != NULL || ch != '/') {
        return match;
    }

    if (m279_plan_local_file(text)) {
        return (char *)text + strlen(text);
    }

    return NULL;
}

/*
 * LLM_PLAN.C's legacy candidate predicate uses strchr(candidate, '/') as its
 * generic-path test. Redirect only subsequent calls in this translation unit;
 * the wrapper is identical for every character except '/' and only broadens
 * that one predicate to known flat-root project filenames.
 */
#define strchr m279_plan_strchr
