`gba-link-agent.gba` is the stand-in game from `omega-de-kernel/tests/agent`
already patched with the link agent (`tools/agent_patch.py`), so the agent
can be tried on a real GBA before the kernel patches games itself.
Rebuild: `omega-de-kernel/tests/agent/run.sh`, then copy `out/patched.gba`.
