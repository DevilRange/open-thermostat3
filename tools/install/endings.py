"""What the system tells a program that shall end: Ctrl-C, a closed window, an order to stop. The thermostat has to be started again first."""
import contextlib
import signal
import threading

SIGNALS = tuple(getattr(signal, name) for name in ('SIGINT', 'SIGHUP', 'SIGTERM', 'SIGBREAK') if hasattr(signal, name))


def treat_like_ctrl_c():
    """Only the first one counts, so that a second Ctrl-C does not break off the restart."""
    def stop(*_):
        for number in SIGNALS:
            signal.signal(number, signal.SIG_IGN)
        raise KeyboardInterrupt
    for number in SIGNALS:
        signal.signal(number, stop)


@contextlib.contextmanager
def ignored():
    """For the few seconds of the restart."""
    if threading.current_thread() is not threading.main_thread():
        yield
        return
    before = [(number, signal.signal(number, signal.SIG_IGN)) for number in SIGNALS]
    try:
        yield
    finally:
        for number, handler in before:
            signal.signal(number, handler)
