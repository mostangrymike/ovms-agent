#ifndef LLM_SUBAGENT_H
#define LLM_SUBAGENT_H

#include "agent.h"

char *llm_subagent_run(agent_state *state, const char *arguments);
char *llm_subagent_run_named(agent_state *state,
                             const char *name,
                             const char *prompt);
void llm_show_subagent_delegate(agent_state *state,
                                const char *arguments);

#endif /* LLM_SUBAGENT_H */
