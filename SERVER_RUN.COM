$!===========================================================
$! SERVER_RUN.COM - run the OVMS Agent service with restart
$!===========================================================
$! Intended for a batch job:
$!   $ SUBMIT/NOPRINT/AFTER=0/LOG=SERVER.LOG SERVER_RUN.COM
$! Stop the job with SHOW QUEUE/BATCH and DELETE/ENTRY=<entry>.
$ SET NOON
$ SET DEFAULT 'F$PARSE(F$ENVIRONMENT("PROCEDURE"),,,"DIRECTORY")'
$ DEFINE OVMS_AGENT_TUI OFF
$ SERVER_LOOP:
$ DEFINE SYS$INPUT NLA0:
$ DEFINE OVMS_AGENT_ONESHOT "SERVER/START"
$ @OVMS_AGENT
$ WRITE SYS$OUTPUT "OVMS Agent service exited; restarting in 5 seconds."
$ WAIT 00:00:05
$ GOTO SERVER_LOOP
