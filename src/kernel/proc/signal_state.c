#include <stddef.h>

#include "kernel/signal_state.h"

void
os_signal_state_init(struct os_signal_state *state)
{
	state->pending = 0;
	state->blocked = 0;
}

void
os_signal_actions_init(struct os_signal_actions *actions)
{
	unsigned int i;

	for (i = 0; i < OS_SIGNAL_COUNT; i++)
		actions->actions[i] = (struct os_signal_action){0};
}

bool
os_signal_valid(unsigned int signo)
{
	switch (signo) {
	case OS_SIGHUP:
	case OS_SIGINT:
	case 3U: /* SIGQUIT */
	case 6U: /* SIGABRT */
	case 8U: /* SIGFPE */
	case OS_SIGKILL:
	case OS_SIGUSR1:
	case 11U: /* SIGSEGV */
	case 12U: /* SIGUSR2 */
	case OS_SIGPIPE:
	case OS_SIGALRM:
	case OS_SIGTERM:
	case OS_SIGCHLD:
	case OS_SIGIO:
		return true;
	default:
		return false;
	}
}

bool
os_signal_action_valid(unsigned int signo,
	const struct os_signal_action *action)
{
	if (action == NULL || !os_signal_valid(signo))
		return false;
	if (signo == OS_SIGKILL)
		return action->handler == OS_SIGNAL_DEFAULT &&
		    action->restorer == 0;
	if (action->handler == OS_SIGNAL_DEFAULT ||
	    action->handler == OS_SIGNAL_IGNORE)
		return action->restorer == 0;
	return action->restorer != 0;
}

bool
os_signal_set_action(struct os_signal_actions *actions, unsigned int signo,
	const struct os_signal_action *action,
	struct os_signal_action *previous)
{
	if (actions == NULL || !os_signal_action_valid(signo, action))
		return false;
	if (previous != NULL)
		*previous = actions->actions[signo];
	actions->actions[signo] = *action;
	return true;
}

bool
os_signal_queue(struct os_signal_state *state, unsigned int signo)
{
	if (state == NULL)
		return false;
	return os_signal_queue_pending(&state->pending, signo);
}

bool
os_signal_queue_pending(uint64_t *pending, unsigned int signo)
{
	if (pending == NULL || !os_signal_valid(signo))
		return false;
	*pending |= 1ULL << signo;
	return true;
}

unsigned int
os_signal_take_pending(uint64_t *pending, uint64_t blocked)
{
	unsigned int i;

	if (pending == NULL)
		return 0;
	for (i = 0; i < OS_SIGNAL_COUNT; i++) {
		unsigned int signo = i == 0 ? OS_SIGKILL : i;
		uint64_t bit = 1ULL << signo;

		if ((*pending & bit) != 0 &&
		    (signo == OS_SIGKILL || (blocked & bit) == 0) &&
		    os_signal_valid(signo)) {
			*pending &= ~bit;
			return signo;
		}
	}
	return 0;
}

unsigned int
os_signal_take(struct os_signal_state *state)
{
	return state == NULL ? 0 :
	    os_signal_take_pending(&state->pending, state->blocked);
}

bool
os_signal_user_stack(uint64_t interrupted_rsp, uint64_t *handler_rsp)
{
	uint64_t result;

	if (handler_rsp == NULL || interrupted_rsp < 144)
		return false;
	result = ((interrupted_rsp - 144) & ~15ULL) + 8;
	if (result >= interrupted_rsp || interrupted_rsp - result > 144)
		return false;
	*handler_rsp = result;
	return true;
}

void
os_signal_fork_state(const struct os_signal_state *parent,
	struct os_signal_state *child)
{
	child->pending = 0;
	child->blocked = parent->blocked;
}

void
os_signal_fork_actions(const struct os_signal_actions *parent,
	struct os_signal_actions *child)
{
	for (unsigned int i = 0; i < OS_SIGNAL_COUNT; i++)
		child->actions[i] = parent->actions[i];
}

void
os_signal_exec_actions(struct os_signal_actions *actions)
{
	unsigned int i;

	for (i = 0; i < OS_SIGNAL_COUNT; i++) {
		if (actions->actions[i].handler != OS_SIGNAL_IGNORE)
			actions->actions[i] = (struct os_signal_action){0};
	}
}
