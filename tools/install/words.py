"""What several files say."""


class Stop(Exception):
    """The tool cannot go on. The text is for the user: what is wrong, and what to do."""


class Lost(Stop):
    """The connection broke off. What helps is the same command once more."""


def address(mac):
    return ':'.join(f'{byte:02x}' for byte in mac)


def megabytes(size):
    return f'{size / 0x100000:g} MB'
