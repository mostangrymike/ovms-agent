$!===========================================================
$! SERVER_START.COM - submit the OVMS Agent service runner
$!===========================================================
$! The service keeps running after this procedure exits.
$! Stop it with:
$!   $ SHOW QUEUE/BATCH
$!   $ DELETE/ENTRY=<entry>
$ SET NOON
$ SET DEFAULT 'F$PARSE(F$ENVIRONMENT("PROCEDURE"),,,"DIRECTORY")'
$ SUBMIT/NOPRINT/AFTER=0/LOG=SERVER.LOG SERVER_RUN.COM
$ EXIT
