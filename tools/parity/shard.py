"""shard.py -- case sharding for the long parity harnesses (CLAUDE.md "More speed", S1, Milestone 101).

A harness splits its case chunks over N worker processes (tools/parity/emu_shard.sh): every worker generates ALL
cases in the same order (so the random streams and the case set are unchanged) and runs only its chunks -- with
EMU_SHARD_CLAIM=<dir> (emu_shard.sh sets it) the chunks it claims first (balanced: a worker takes the next free chunk
when it finishes one), else those whose index i satisfies i % N == shard; it then dumps its coverage set / path counters / totals (dump()). A final merge run
(EMU_MERGE=<json files>) runs no case and prints the usual report from the merged data (merge()): sets are united,
counters and totals summed. Same cases, same gates.
"""
import json
import os


def spec():
    """(shard, n) from EMU_SHARD="<i>/<n>", or None (an unsharded run)."""
    s = os.environ.get("EMU_SHARD")
    if not s:
        return None
    i, n = s.split("/")
    return int(i), int(n)


def mine(idx):
    """Whether this process runs chunk `idx` (always, unsharded; never, in the merge run)."""
    if merging():
        return False
    s = spec()
    if s is None:
        return True
    claims = os.environ.get("EMU_SHARD_CLAIM")
    if claims:  # dynamic balance: the first worker to reach a chunk claims it (an exclusive create)
        try:
            os.close(os.open(os.path.join(claims, str(idx)), os.O_CREAT | os.O_EXCL | os.O_WRONLY))
            return True
        except FileExistsError:
            return False
    return idx % s[1] == s[0]


def merging():
    return bool(os.environ.get("EMU_MERGE"))


def dump(**kw):
    """Writes this shard's data (sets as sorted lists, dicts of counters, numbers) to EMU_SHARD_OUT."""
    out = {}
    for k, v in kw.items():
        out[k] = {"set": sorted(v)} if isinstance(v, set) else v
    with open(os.environ["EMU_SHARD_OUT"], "w") as f:
        json.dump(out, f)


def merge():
    """The merged data of every EMU_MERGE file: sets united, dict counters and numbers summed."""
    out = {}
    for p in os.environ["EMU_MERGE"].split(","):
        with open(p) as f:
            d = json.load(f)
        for k, v in d.items():
            if isinstance(v, dict) and set(v) == {"set"}:
                out.setdefault(k, set()).update(v["set"])
            elif isinstance(v, dict):
                o = out.setdefault(k, {})
                for a, b in v.items():
                    o[a] = o.get(a, 0) + b
            else:
                out[k] = out.get(k, 0) + v
    return out
