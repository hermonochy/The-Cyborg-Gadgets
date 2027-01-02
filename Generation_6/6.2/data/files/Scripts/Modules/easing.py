"""Smooth movements for animations. A module for other scripts: import easing"""


def ease_out(share):
    """Quick at first, then slower. share goes from 0 to 1."""
    return 1 - (1 - share) ** 3


def ease_in_out(share):
    return share * share * (3 - 2 * share)


def between(first, last, share):
    return first + (last - first) * share
