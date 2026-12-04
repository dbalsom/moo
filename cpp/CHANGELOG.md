# MOO ChangeLog
 ## v1.2
  - Read MOO 1.2 files.
  - Expose INTR, NMI and BUSY in pin bitfield #0 (bits 4, 5 and 6).
  - Normalize 8088/8086/V20/V30 bus status to S0-S2 pin values while preserving
    support for the legacy MOO 1.0/1.1 encoding.

 ## v1.1
  - Refactored `Reader` into class
  - Added optional gzip support (define `MOO_USE_ZLIB`)
  - Added << operator for register enums. 
  - Don't mask initial registers
  - Added enum iterator for `REG16` and `REG32` enums
  - MooHeader.GetVersion now returns std::pair<>
  - Added a basic `CMakeLists.txt` file for building the example program

 ## v1.0 - Initial release