#include <stdio.h>
#include "LLM_TOOL_SCHEMA.H"
#include "LLM_AUTO.H"
#include "PLUGIN_MANAGER.H"

static int schema_read_tools(FILE *file)
{
    return fputs(
        "{\"type\":\"function\",\"name\":\"list_directory\","
        "\"description\":\"List entries in one project-relative directory. Use dot for the project root.\","
        "\"parameters\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}},"
        "\"required\":[\"path\"],\"additionalProperties\":false},\"strict\":true},"
        "{\"type\":\"function\",\"name\":\"read_file\","
        "\"description\":\"Read one project-relative text file; optional start_line and end_line request an inclusive range and must be supplied together.\","
        "\"parameters\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},"
        "\"start_line\":{\"type\":\"integer\",\"minimum\":1},"
        "\"end_line\":{\"type\":\"integer\",\"minimum\":1}},"
        "\"required\":[\"path\"],\"additionalProperties\":false},\"strict\":false},"
        "{\"type\":\"function\",\"name\":\"read_file_range\","
        "\"description\":\"Read an inclusive line range from one project-relative text file.\","
        "\"parameters\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},"
        "\"start_line\":{\"type\":\"integer\",\"minimum\":1},"
        "\"end_line\":{\"type\":\"integer\",\"minimum\":1}},"
        "\"required\":[\"path\",\"start_line\",\"end_line\"],"
        "\"additionalProperties\":false},\"strict\":true},"
        "{\"type\":\"function\",\"name\":\"search_file\","
        "\"description\":\"Search one project-relative text file for a literal string.\","
        "\"parameters\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},"
        "\"pattern\":{\"type\":\"string\"}},"
        "\"required\":[\"path\",\"pattern\"],\"additionalProperties\":false},\"strict\":true}",
        file
    ) != EOF;
}

static int schema_create_tool(FILE *file)
{
    return fputs(
        "{\"type\":\"function\",\"name\":\"create_file\","
        "\"description\":\"Create one new project-relative text file. The destination must not already exist.\","
        "\"parameters\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},"
        "\"content\":{\"type\":\"string\"}},"
        "\"required\":[\"path\",\"content\"],\"additionalProperties\":false},\"strict\":true}",
        file
    ) != EOF;
}

static int schema_patch_tool(FILE *file)
{
    return fputs(
        "{\"type\":\"function\",\"name\":\"structured_patch\","
        "\"description\":\"Apply one complete atomic existing-file edit. "
        "The patch string contains one or more exact non-overlapping @@OLD, "
        "@@NEW, @@END hunks. All hunks are validated against the original "
        "file before any write. In ordinary AGENT/WRITE this is the only "
        "existing-file write tool, so include every requested coupled edit "
        "in this one call.\","
        "\"parameters\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},"
        "\"patch\":{\"type\":\"string\"}},"
        "\"required\":[\"path\",\"patch\"],\"additionalProperties\":false},\"strict\":true}",
        file
    ) != EOF;
}

static int schema_build_source_tool(FILE *file)
{
    return fputs(
        "{\"type\":\"function\",\"name\":\"build_source\","
        "\"description\":\"Build or execute one project-relative source using the validated native toolchain profile selected by source extension. Compiled profiles compile then link; compile-only profiles compile once without linking; interpreted profiles execute the configured interpreter command once; procedure profiles execute one validated DCL command procedure once. Execution requires full approval, guarded writes, and DCL execution.\","
        "\"parameters\":{\"type\":\"object\",\"properties\":{\"source\":{\"type\":\"string\"}},"
        "\"required\":[\"source\"],\"additionalProperties\":false},\"strict\":true}",
        file
    ) != EOF;
}

static int schema_skill_tool(FILE *file)
{
    return fputs(
        "{\"type\":\"function\",\"name\":\"load_skill\","
        "\"description\":\"Load the full text of one discovered skill by name.\","
        "\"parameters\":{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"}},"
        "\"required\":[\"name\"],\"additionalProperties\":false},\"strict\":true}",
        file
    ) != EOF;
}

static int schema_subagent_tool(FILE *file)
{
    return fputs(
        "{\"type\":\"function\",\"name\":\"subagent\","
        "\"description\":\"Run one discovered read-only subagent in an isolated context and return its bounded result.\","
        "\"parameters\":{\"type\":\"object\",\"properties\":{\"agent\":{\"type\":\"string\"},"
        "\"prompt\":{\"type\":\"string\"}},"
        "\"required\":[\"agent\",\"prompt\"],\"additionalProperties\":false},\"strict\":true}",
        file
    ) != EOF;
}

static int schema_extension_tools(FILE *file, int include_subagent)
{
    if (file == NULL) return 0;
    if (fputc(',', file) == EOF || !schema_skill_tool(file)) return 0;
    if (!plugin_write_tools_schema(file)) return 0;
    if (include_subagent) {
        if (fputc(',', file) == EOF || !schema_subagent_tool(file)) return 0;
    }
    return 1;
}

int write_agent_tools(FILE *file)
{
    if (file == NULL) return 0;
    if (fputs("\"tools\":[", file) == EOF) return 0;
    if (!schema_read_tools(file)) return 0;
    if (!schema_extension_tools(file, 1)) return 0;
    return fputc(']', file) != EOF;
}

int write_subagent_tools(FILE *file)
{
    if (file == NULL) return 0;
    if (fputs("\"tools\":[", file) == EOF) return 0;
    if (!schema_read_tools(file)) return 0;
    if (!schema_extension_tools(file, 0)) return 0;
    return fputc(']', file) != EOF;
}

int write_agent_tools_atomic(FILE *file)
{
    if (file == NULL) return 0;
    if (fputs("\"tools\":[", file) == EOF) return 0;
    if (!schema_read_tools(file)) return 0;
    if (!schema_extension_tools(file, 1)) return 0;
    if (fputc(',', file) == EOF || !schema_patch_tool(file)) return 0;
    if (fputc(',', file) == EOF || !schema_create_tool(file)) return 0;
    if (fputc(',', file) == EOF || !schema_build_source_tool(file)) return 0;
    return fputc(']', file) != EOF;
}

int write_agent_tools_with_replace(FILE *file)
{
    if (llm_auto_atomic_write()) {
        return write_agent_tools_atomic(file);
    }

    if (file == NULL) return 0;
    if (fputs("\"tools\":[", file) == EOF) return 0;
    if (!schema_read_tools(file)) return 0;
    if (!schema_extension_tools(file, 1)) return 0;

    if (fputs(
        ",{\"type\":\"function\",\"name\":\"replace_text\","
        "\"description\":\"Replace one exact, unique text block in a project-relative file.\","
        "\"parameters\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},"
        "\"old_text\":{\"type\":\"string\"},\"new_text\":{\"type\":\"string\"}},"
        "\"required\":[\"path\",\"old_text\",\"new_text\"],"
        "\"additionalProperties\":false},\"strict\":true},"
        "{\"type\":\"function\",\"name\":\"replace_lines\","
        "\"description\":\"Replace one inclusive line range in a project-relative text file.\","
        "\"parameters\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},"
        "\"first_line\":{\"type\":\"integer\",\"minimum\":1},"
        "\"last_line\":{\"type\":\"integer\",\"minimum\":1},"
        "\"new_text\":{\"type\":\"string\"}},"
        "\"required\":[\"path\",\"first_line\",\"last_line\",\"new_text\"],"
        "\"additionalProperties\":false},\"strict\":true},",
        file
    ) == EOF) return 0;

    if (!schema_patch_tool(file)) return 0;
    if (fputc(',', file) == EOF || !schema_create_tool(file)) return 0;
    if (fputc(',', file) == EOF || !schema_build_source_tool(file)) return 0;
    return fputc(']', file) != EOF;
}

int write_agent_tools_with_create(FILE *file)
{
    if (file == NULL) return 0;
    if (fputs("\"tools\":[", file) == EOF) return 0;
    if (!schema_read_tools(file)) return 0;
    if (!schema_extension_tools(file, 1)) return 0;
    if (fputc(',', file) == EOF) return 0;
    if (!schema_create_tool(file)) return 0;
    return fputc(']', file) != EOF;
}

int write_build_agent_tools(FILE *file)
{
    if (file == NULL) return 0;
    return fputs(
        "\"tools\":[{\"type\":\"function\",\"name\":\"run_build\","
        "\"description\":\"Run the fixed project BUILD.COM command procedure and return captured output and status.\","
        "\"parameters\":{\"type\":\"object\",\"properties\":{},\"required\":[],"
        "\"additionalProperties\":false},\"strict\":true}]",
        file
    ) != EOF;
}
