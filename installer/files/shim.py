"""shim.py <script> [arguments]   runs one of the translator's scripts with the same results on every system:
Unix line ends in what it writes, and a stand-in for the `resource` module that Windows does not have."""
import builtins, os, runpy, sys, types
_open = builtins.open
def open_(file, mode='r', buffering=-1, encoding=None, errors=None, newline=None, *a, **k):
    if 'b' not in mode and newline is None and any(c in mode for c in 'wax+'): newline = '\n'
    return _open(file, mode, buffering, encoding, errors, newline, *a, **k)
builtins.open = open_
try: import resource
except ImportError:
    m = types.ModuleType('resource'); m.RUSAGE_SELF = 0; m.getrusage = lambda who: types.SimpleNamespace(ru_maxrss=0); sys.modules['resource'] = m
sys.argv = sys.argv[1:]; sys.path[0] = os.path.dirname(os.path.abspath(sys.argv[0]))
runpy.run_path(sys.argv[0], run_name='__main__')
