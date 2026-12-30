PROGRAM motor_latch
  VAR
    start AT %IX0.0 : BOOL;
    stop  AT %IX0.1 : BOOL;
    motor AT %QX0.0 : BOOL;
  END_VAR
  motor := (start OR motor) AND NOT stop;
END_PROGRAM
CONFIGURATION Config0
  RESOURCE Res0 ON PLC
    TASK main(INTERVAL := T#20ms, PRIORITY := 0);
    PROGRAM inst0 WITH main : motor_latch;
  END_RESOURCE
END_CONFIGURATION
