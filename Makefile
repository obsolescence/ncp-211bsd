# ncp-211bsd — the test-bed demo in one command
#
#   make          build the test bed: download the disk images (from
#                 obsolescence.dev/pidp11/) and build the simulators
#                 (open-simh + the ACC LH-DH/11 IMP device + the H316 IMP)
#   make start    boot the Unix V6, the two H316 IMPs and the 2.11BSD,
#                 log in to the 2.11BSD and attach its console (tmux)
#   make stop     shut the test bed down
#   make status   what is running
#
# Requirements: python3, tmux (needed for `make start`), a C compiler and
# make (for the simulator build on the first `make`).
#
# Everything lands in development/work/testbed/:
#   images/  the disk images (bsd211.dsk, v6.dsk)
#   bin/     the simulators (pdp11, h316)
#   run/     the per-node .ini and console.log

.PHONY: all testbed start stop status

all: testbed

testbed:
	@python3 development/work/testbed/setup.py

start:
	@python3 development/work/testbed/start.py

stop:
	@python3 development/work/testbed/tb.py down imp1 imp2 v6 bsd

status:
	@python3 development/work/testbed/tb.py status
