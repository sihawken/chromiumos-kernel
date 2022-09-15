#!/usr/bin/env python3
"""Does presubmit checks for kernel technical debt.

This is intended to be used by `repo`. For more information, please see
https://chromium.googlesource.com/chromiumos/repohooks/+/refs/heads/main/README.md.

Enforces the following rules:
  - If a patch is not from upstream, a UPSTREAM-TASK tag must be present
"""

import os
import re
import subprocess
import sys


TECH_DEBT_MSG = 'This patch is not fully upstream. Please open a tracking bug here: go/cros-kernel-technical-debt-bug and add a label UPSTREAM-TASK=b:XXXX referencing it. A member of the review committee will review the CL. Thank you'


def check_tech_debt(commit):
    """Inspect commit messages to validate tech_debt tags."""
    commit_message = subprocess.check_output(
        ['git', 'log', '-n', '1', '--format=%B', commit],
        encoding='utf-8',
    )
    if not commit_message.startswith(('CHROMIUM:', 'WIP:', 'FROMLIST:')):
        return True

    if re.search(r'\nUPSTREAM-TASK=b:\d+[ \t]*\n', commit_message):
        return True

    print(TECH_DEBT_MSG, file=sys.stderr)
    return False


def main():
    """Main function."""

    presubmit_commit = os.environ.get('PRESUBMIT_COMMIT')
    if presubmit_commit is None:
        sys.exit('Need a value for PRESUBMIT_COMMIT')

    if not check_tech_debt(presubmit_commit):
        sys.exit(1)


if __name__ == '__main__':
    main()
