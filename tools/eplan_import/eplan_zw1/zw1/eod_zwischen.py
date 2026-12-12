"""Intermediate results of the decoder, kept in memory (instead of parsed.pkl / ins130.pkl in the work folder).

The steps parseall -> ins130 -> export* run in the same process; nothing is pickled or loaded from files of
unknown origin."""
PARSED = None      # {file name: {record id: {...}}} from parseall
INS = {}           # Instance.eod records referenced by connections (ins130)
