Zero Latency De-Esser 1.0.0 for Windows  (VST3, 64-bit)
Developer: CDXXXVI
License: GPL-3.0 - see the project repository for the full text.

WHAT IS IN THIS FOLDER
----------------------
  ZeroLatencyDeEsser.vst3   the plug-in itself (a 64-bit VST3 DLL)
  portable-install.cmd      install for the current user only (no admin rights)
  portable-uninstall.cmd    remove the per-user install
  README.txt                this file

WHERE IT GOES
-------------
  portable-install.cmd copies the plug-in to
    %LOCALAPPDATA%\Programs\Common\VST3\ZeroLatencyDeEsser.vst3

  The regular installer (ZeroLatencyDeEsser-1.0.0-windows-x64-setup.exe)
  installs it for all users into
    C:\Program Files\Common Files\VST3\ZeroLatencyDeEsser.vst3
  and registers itself in Settings -> Apps -> Installed apps.

  Both folders are scanned by default by Cubase, Nuendo, Studio One, REAPER,
  Bitwig, FL Studio, Live 11+, Adobe Audition, DaVinci Resolve and others.
  If your DAW uses a custom VST3 folder, point it at the folder above or copy
  the .vst3 file there yourself.

REQUIREMENTS
------------
  Windows 10 or 11, 64-bit. 32-bit hosts cannot load a 64-bit VST3 plug-in.

AFTER INSTALLING
----------------
  Close the DAW completely, start it again and rescan VST3 plug-ins:
    Cubase / Nuendo : Studio -> VST Plug-in Manager -> Rescan All
    Studio One      : View -> Plug-in Manager -> Update Plug-in List
    REAPER          : Preferences -> Plug-ins -> VST -> Re-scan
    Bitwig          : Settings -> Plug-ins -> Rescan
    FL Studio       : Options -> Manage plug-ins -> Find more plug-ins
  The plug-in appears as "Zero-Latency De-Esser" (vendor CDXXXVI).

CONTROLS
--------
  Bypass          On/Off - passes the dry signal through
  Frequency       2000 ... 12000 Hz, default 5000 Hz - centre of the sibilance
                  detection band (type an exact value: "7.5 kHz", "7500", ...)
  Bandwidth (Q)   0.5 ... 8.0, default 1.41 - width of the detection band
  Threshold       -60 ... 0 dBFS, default -12 dB - band level where reduction starts
  Ratio           1 ... 10, default 4 - how strongly sibilance above threshold is reduced
  Attack          0.1 ... 100 ms, default 5 ms
  Release         10 ... 500 ms, default 80 ms
  Mode            FULL | PARALLEL, default PARALLEL (only the sibilant band is reduced)
  Make-Up Gain    0 ... 12 dB, default 0 dB
  Sibilance Analyzer  live input/output spectrum, removed energy (CUT) and the
                  detector band curve with its -3 dB zone
  GR meter        current gain reduction in dB (0 ... -30 dB)

  Click a numeric value to type an exact one (Enter/Tab/click away commits,
  Esc cancels). Arrow keys nudge the focused slider by 1%, Page Up/Down by 10%.

TROUBLESHOOTING
---------------
  * The installer cannot write the file - close the DAW and any plug-in
    scanner, then run the installer again.
  * The plug-in does not show up - make sure the DAW scans one of the two
    VST3 folders above, then restart the DAW (a full restart, not just a
    rescan, is needed the first time a new plug-in appears).
