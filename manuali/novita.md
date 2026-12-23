# EX-OS — What's new

**🇬🇧 English** · [🇮🇹 Italiano](novita.it.md)

[← README](../README.md) · [All the manuals](../README.md#the-manuals)

**Contents**

- [Type the next command while the first one runs; ssh shows at once what a program prints (kbd.drv 0.018, sshd 0.005, kernel 0.409) — tested in QEMU](#type-the-next-command-while-the-first-one-runs-ssh-shows-at-once-what-a-program-prints-kbddrv-0018-sshd-0005-kernel-0409--tested-in-qemu)
- [NVMe disks are seen, installed on and started from; GPT and MBR tables on disks with 4096-byte blocks (kernel 0.409, svga.drv 0.010, voci 201 and 183) — tested in QEMU](#nvme-disks-are-seen-installed-on-and-started-from-gpt-and-mbr-tables-on-disks-with-4096-byte-blocks-kernel-0409-svgadrv-0010-voci-201-and-183--tested-in-qemu)
- [Waits last what they say, files go past 2 GB, real process groups and sessions (kernel 0.409, ext4.mod 0.016, sh 0.023, ls 0.007) — tested in QEMU](#waits-last-what-they-say-files-go-past-2-gb-real-process-groups-and-sessions-kernel-0409-ext4mod-0016-sh-0023-ls-0007--tested-in-qemu)
- [Pipes hold 64 KB, flock follows the open file, writev is one write, ulimit -f is obeyed (kernel 0.409, voce 198) — tested in QEMU](#pipes-hold-64-kb-flock-follows-the-open-file-writev-is-one-write-ulimit--f-is-obeyed-kernel-0409-voce-198--tested-in-qemu)
- [Floating-point numbers are read and written exactly, a complete scanf, malloc no longer brings a program down at 32 bit (kernel 0.409, listabug.txt) — tested in QEMU](#floating-point-numbers-are-read-and-written-exactly-a-complete-scanf-malloc-no-longer-brings-a-program-down-at-32-bit-kernel-0409-listabugtxt--tested-in-qemu)
- [Accented letters are letters, TZ chooses the time zone, regular expressions as on Linux, strftime and strptime complete (kernel 0.409, tzdata 2026f) — tested in QEMU](#accented-letters-are-letters-tz-chooses-the-time-zone-regular-expressions-as-on-linux-strftime-and-strptime-complete-kernel-0409-tzdata-2026f--tested-in-qemu)
- [The machine no longer stops while starting because of a broken process queue; the Start menu shows newly installed programs at once (kernel 0.408, pm 0.041) — tested in QEMU](#the-machine-no-longer-stops-while-starting-because-of-a-broken-process-queue-the-start-menu-shows-newly-installed-programs-at-once-kernel-0408-pm-0041--tested-in-qemu)
- [No program stops the machine any more at 64 bit; a damaged stick no longer blocks the files; netupdate reads lists of any size (kernel 0.407, ext4.mod 0.015, netupdate 0.064, voce 198) — tested in QEMU](#no-program-stops-the-machine-any-more-at-64-bit-a-damaged-stick-no-longer-blocks-the-files-netupdate-reads-lists-of-any-size-kernel-0407-ext4mod-0015-netupdate-0064-voce-198--tested-in-qemu)
- [Whoever waits for the disk sleeps, and an interrupt wakes at once: quicker reads and answers on an idle machine (kernel 0.406, voce 194) — tested in QEMU](#whoever-waits-for-the-disk-sleeps-and-an-interrupt-wakes-at-once-quicker-reads-and-answers-on-an-idle-machine-kernel-0406-voce-194--tested-in-qemu)
- [PIE programs start, the users' supplementary groups, chown and the errors as on Linux (kernel 0.404, voce 189) — tested in QEMU](#pie-programs-start-the-users-supplementary-groups-chown-and-the-errors-as-on-linux-kernel-0404-voce-189--tested-in-qemu)
- [USB sticks read and write much faster; the screen at 640x480 without VESA too (kernel 0.403, xhci.drv 0.011, ehci.drv 0.008, ohci.drv 0.015, uhci.drv 0.011, svga.drv 0.009, voci 184 and 196) — tested in QEMU](#usb-sticks-read-and-write-much-faster-the-screen-at-640x480-without-vesa-too-kernel-0403-xhcidrv-0011-ehcidrv-0008-ohcidrv-0015-uhcidrv-0011-svgadrv-0009-voci-184-and-196--tested-in-qemu)
- [Code put into data no longer runs; any program could stop the machine with one read() (kernel 0.399-0.402, voci 179 and 193) — tested in QEMU](#code-put-into-data-no-longer-runs-any-program-could-stop-the-machine-with-one-read-kernel-0399-0402-voci-179-and-193--tested-in-qemu)
- [GPT disks are read; install on a USB stick no longer writes to the first disk (kernel 0.400, voce 179) — tested in QEMU](#gpt-disks-are-read-install-on-a-usb-stick-no-longer-writes-to-the-first-disk-kernel-0400-voce-179--tested-in-qemu)
- [64-bit UEFI boot: the CD starts from BIOS and from UEFI, usb64uefi.img for the sticks; keyboard, mouse, sticks and hubs together on USB 3 (kernel 0.398, xhci.drv 0.010, kbd.drv 0.016, pci.drv 0.003, item 192) — tested in QEMU](#64-bit-uefi-boot-the-cd-starts-from-bios-and-from-uefi-usb64uefiimg-for-the-sticks-keyboard-mouse-sticks-and-hubs-together-on-usb-3-kernel-0398-xhcidrv-0010-kbddrv-0016-pcidrv-0003-item-192--tested-in-qemu)
- [Two new games: EXLander, the Moon landing, and EXSnake, the crystal snake (voce 191) — tested in QEMU](#two-new-games-exlander-the-moon-landing-and-exsnake-the-crystal-snake-voce-191--tested-in-qemu)
- [vsftpd, the FTP server, and FileZilla; the 32-bit boot that now and then ended in a panic fixed in the loader; chroot, effective and saved uids, sockets sent to another process (kernel 0.397, ip.drv 0.032, voce 189) — tested in QEMU](#vsftpd-the-ftp-server-and-filezilla-the-32-bit-boot-that-now-and-then-ended-in-a-panic-fixed-in-the-loader-chroot-effective-and-saved-uids-sockets-sent-to-another-process-kernel-0397-ipdrv-0032-voce-189--tested-in-qemu)
- [SIGIO for the programs that ask for it, stat and readdir in Linux's shape, the holes left by munmap reused, MULTIKEY in the Terminale (kernel 0.395, wserver 0.035, libexwin.so 0.001, D67, D57, D64, D54) — tested in QEMU](#sigio-for-the-programs-that-ask-for-it-stat-and-readdir-in-linuxs-shape-the-holes-left-by-munmap-reused-multikey-in-the-terminale-kernel-0395-wserver-0035-libexwinso-0001-d67-d57-d64-d54--tested-in-qemu)
- [ExPdfViewer reads PDF documents in a window (expdfviewer 0.001, voce 188) — tested in QEMU](#expdfviewer-reads-pdf-documents-in-a-window-expdfviewer-0001-voce-188--tested-in-qemu)
- [GIMP opens HEIC, AVIF, JPEG XL, OpenEXR, FITS, WMF, QOI and PostScript pictures, and writes MNG (Ghostscript 10.08.1, voce 186) — tested in QEMU](#gimp-opens-heic-avif-jpeg-xl-openexr-fits-wmf-qoi-and-postscript-pictures-and-writes-mng-ghostscript-10081-voce-186--tested-in-qemu)
- [GIMP opens WebP pictures, and its formats are tested one by one (libwebp 1.6.0, voce 186) — tested in QEMU](#gimp-opens-webp-pictures-and-its-formats-are-tested-one-by-one-libwebp-160-voce-186--tested-in-qemu)
- [ExEditor and ExIDE write code: the list of names, line numbers, the colours of seven languages, suggestions while you type (exeditor 0.011, exide 0.033, excodice.so 0.003, exwin.so 0.049, voce 185) — tested in QEMU](#exeditor-and-exide-write-code-the-list-of-names-line-numbers-the-colours-of-seven-languages-suggestions-while-you-type-exeditor-0011-exide-0033-excodiceso-0003-exwinso-0049-voce-185--tested-in-qemu)
- [The screen's resolution changes without a reboot (kernel 0.393, wserver 0.034, exwin.so 0.047, pm 0.040, bga.drv 0.003, svga.drv 0.008, hwconfig 0.013, vmsvga.drv 0.003, nv50.drv 0.017, host 0.002, voce 184) — tested in QEMU](#the-screens-resolution-changes-without-a-reboot-kernel-0393-wserver-0034-exwinso-0047-pm-0040-bgadrv-0003-svgadrv-0008-hwconfig-0013-vmsvgadrv-0003-nv50drv-0017-host-0002-voce-184--tested-in-qemu)
- [Programs speak Italian, printf with %1$s, fork with busy threads, the environment from several threads, iconv's code pages (kernel 0.391, ld-exos.so, voce 180) — tested in QEMU](#programs-speak-italian-printf-with-1s-fork-with-busy-threads-the-environment-from-several-threads-iconvs-code-pages-kernel-0391-ld-exosso-voce-180--tested-in-qemu)
- [GIMP 3.2.8 installs from the network, every GTK program finds its fonts, fopen with rb+ writes (fontconfig 2.18.4, voci 178-181) — tested in QEMU and on the .253](#gimp-328-installs-from-the-network-every-gtk-program-finds-its-fonts-fopen-with-rb-writes-fontconfig-2184-voci-178-181--tested-in-qemu-and-on-the-253)
- [ExIDE's projects build at 64 bit, line numbers in its editor, drop-down lists that scroll, chown user:group (exide 0.032, exwin.so 0.046, exirc 0.002, chmod 0.002, voci 174-176) — tested in QEMU](#exides-projects-build-at-64-bit-line-numbers-in-its-editor-drop-down-lists-that-scroll-chown-usergroup-exide-0032-exwinso-0046-exirc-0002-chmod-0002-voci-174-176--tested-in-qemu)
- [FreeBASIC programs read the keyboard and draw at the console and in the Terminale, which now speaks xterm (kernel 0.389, kbd.drv 0.015, exwin.so 0.046, voce 173) — tested in QEMU](#freebasic-programs-read-the-keyboard-and-draw-at-the-console-and-in-the-terminale-which-now-speaks-xterm-kernel-0389-kbddrv-0015-exwinso-0046-voce-173--tested-in-qemu)
- [How a child ended, syscall() with Linux's numbers, who is logged in, the 32-bit boot disk on a set of floppies (kernel 0.388, D44, D45, D46, D47) — tested in QEMU](#how-a-child-ended-syscall-with-linuxs-numbers-who-is-logged-in-the-32-bit-boot-disk-on-a-set-of-floppies-kernel-0388-d44-d45-d46-d47--tested-in-qemu)
- [exirc, the IRC client; the 32-bit CD boots with the logo; named pipes, extended attributes, the umask, POSIX timers (exirc 0.001, wserver 0.031, exwin.so 0.045, pm 0.039, kernel 0.388, voci 166 and 164, D29) — tested in QEMU](#exirc-the-irc-client-the-32-bit-cd-boots-with-the-logo-named-pipes-extended-attributes-the-umask-posix-timers-exirc-0001-wserver-0031-exwinso-0045-pm-0039-kernel-0388-voci-166-and-164-d29--tested-in-qemu)
- [The shutdown asks first, GTK windows as ExWin windows, GTK's icon themes, one environment file for every user (shutdown 0.002, login 0.010, accesso 0.005, netupdate 0.063, voci 168-172) — tested in QEMU](#the-shutdown-asks-first-gtk-windows-as-exwin-windows-gtks-icon-themes-one-environment-file-for-every-user-shutdown-0002-login-0010-accesso-0005-netupdate-0063-voci-168-172--tested-in-qemu)
- [The telnet client for Unix and for the BBSes: TLS, CP437 and ANSI, the answer to ESC[6n, ZMODEM, XMODEM and YMODEM, address book and cache; the console draws the double frames (telnet 0.002, kbd.drv 0.014, kernel 0.387, voce 167) — tested in QEMU](#the-telnet-client-for-unix-and-for-the-bbses-tls-cp437-and-ansi-the-answer-to-esc6n-zmodem-xmodem-and-ymodem-address-book-and-cache-the-console-draws-the-double-frames-telnet-0002-kbddrv-0014-kernel-0387-voce-167--tested-in-qemu)
- [Gestione risorse, the task manager: processes, graphs of CPU, memory, disk, network and GPU, users; the clock's right button (risorse 0.001, kernel 0.385, ip.drv 0.030, wserver 0.029, exwin.so 0.044, orologio 0.004, voce 143) — tested in QEMU](#gestione-risorse-the-task-manager-processes-graphs-of-cpu-memory-disk-network-and-gpu-users-the-clocks-right-button-risorse-0001-kernel-0385-ipdrv-0030-wserver-0029-exwinso-0044-orologio-0004-voce-143--tested-in-qemu)
- [The text cursor in ExOffice and in the login window, File > New opens the other application, Calc writes past its hint (wserver 0.028, exwin.so 0.043, kernel 0.384) — tested in QEMU](#the-text-cursor-in-exoffice-and-in-the-login-window-file--new-opens-the-other-application-calc-writes-past-its-hint-wserver-0028-exwinso-0043-kernel-0384--tested-in-qemu)
- [Comments at the end of a line in the shell (sh 0.021) — tested in QEMU](#comments-at-the-end-of-a-line-in-the-shell-sh-0021--tested-in-qemu)
- [ExOffice, LibreOffice for EX-OS, in the Office group of the Start menu: Writer opens in a window on the desktop (netupdate 0.062, ld-exos.so, kernel 0.383, voce 144) — tested in QEMU](#exoffice-libreoffice-for-ex-os-in-the-office-group-of-the-start-menu-writer-opens-in-a-window-on-the-desktop-netupdate-0062-ld-exosso-kernel-0383-voce-144--tested-in-qemu)
- [Rust in the 64-bit updates: rustc and its std installed by netupdate compile inside EX-OS (rustc 1.101, voce 159) — tested in QEMU](#rust-in-the-64-bit-updates-rustc-and-its-std-installed-by-netupdate-compile-inside-ex-os-rustc-1101-voce-159--tested-in-qemu)
- [LibreOffice converts its first document inside EX-OS; a library is loaded once whatever the path that names it (ld-exos.so, kernel 0.382, voce 144) — tested in QEMU](#libreoffice-converts-its-first-document-inside-ex-os-a-library-is-loaded-once-whatever-the-path-that-names-it-ld-exosso-kernel-0382-voce-144--tested-in-qemu)
- [Symbolic and hard links on ext2 and ext4 disks, ln, and a syscall trace (kernel 0.382, ext4.mod 0.012, voce 144) — tested in QEMU](#symbolic-and-hard-links-on-ext2-and-ext4-disks-ln-and-a-syscall-trace-kernel-0382-ext4mod-0012-voce-144--tested-in-qemu)
- [Unix sockets with a name, a kernel past 512 KB, the install image at 2.88 MB (kernel 0.382, voce 144) — tested in QEMU](#unix-sockets-with-a-name-a-kernel-past-512-kb-the-install-image-at-288-mb-kernel-0382-voce-144--tested-in-qemu)
- [VirtualBox's VMSVGA and VMware's SVGA II with their 2D engine: vmsvga.drv (wserver 0.027, voce 155) — tested in QEMU](#virtualboxs-vmsvga-and-vmwares-svga-ii-with-their-2d-engine-vmsvgadrv-wserver-0027-voce-155--tested-in-qemu)
- [netupdate installs the sound and network drivers a card needs, and says how to turn on the video one (netupdate 0.061, voce 157) — tested in QEMU](#netupdate-installs-the-sound-and-network-drivers-a-card-needs-and-says-how-to-turn-on-the-video-one-netupdate-0061-voce-157--tested-in-qemu)
- [QEMU and VirtualBox screens at any size without a reboot: bga.drv (kernel 0.381, voce 155) — tested in QEMU](#qemu-and-virtualbox-screens-at-any-size-without-a-reboot-bgadrv-kernel-0381-voce-155--tested-in-qemu)
- [Power off through the firmware's own methods: ACPICA runs _PTS and _S5 (kernel 0.381, acpi.mod 0.001, netupdate 0.060, voce 149) — tested in QEMU](#power-off-through-the-firmwares-own-methods-acpica-runs-_pts-and-_s5-kernel-0381-acpimod-0001-netupdate-0060-voce-149--tested-in-qemu)
- [The test PC with a GeForce no longer freezes after an update; back to the previous kernel; a full-size USB key; no white flashes at the login (kernel 0.380, netupdate 0.059, accesso 0.003, exwin.so 0.042) — tested in QEMU and on the test PC](#the-test-pc-with-a-geforce-no-longer-freezes-after-an-update-back-to-the-previous-kernel-a-full-size-usb-key-no-white-flashes-at-the-login-kernel-0380-netupdate-0059-accesso-0003-exwinso-0042--tested-in-qemu-and-on-the-test-pc)
- [The file manager shows the free and total space of the disks you choose (filemgr 0.020, kernel 0.379, voce 156) — tested in QEMU](#the-file-manager-shows-the-free-and-total-space-of-the-disks-you-choose-filemgr-0020-kernel-0379-voce-156--tested-in-qemu)
- [The boot shows the EX-OS logo with a progress bar, then a graphical login (kernel 0.378, login 0.009, accesso 0.001, wserver 0.025, netupdate 0.058, voce 150) — tested in QEMU](#the-boot-shows-the-ex-os-logo-with-a-progress-bar-then-a-graphical-login-kernel-0378-login-0009-accesso-0001-wserver-0025-netupdate-0058-voce-150--tested-in-qemu)
- [Start menu programs that run as root: ExPackage asks for the password and can save (pm 0.036, exwin.so 0.040, kernel 0.378, voce 152) — tested in QEMU](#start-menu-programs-that-run-as-root-expackage-asks-for-the-password-and-can-save-pm-0036-exwinso-0040-kernel-0378-voce-152--tested-in-qemu)
- [Smaller things: the Start menu row under the pointer lights up, no pointer over the screen saver (pm 0.037, exwin.so 0.041, wserver 0.026, salvaschermo 0.002, voci 153 and 154) — tested in QEMU](#smaller-things-the-start-menu-row-under-the-pointer-lights-up-no-pointer-over-the-screen-saver-pm-0037-exwinso-0041-wserver-0026-salvaschermo-0002-voci-153-and-154--tested-in-qemu)
- [Process priority: nice and renice, and every exec after the first one of a boot works again at 64 bit; where a thread stands in /proc (kernel 0.377, voci 143 and 144) — tested in QEMU](#process-priority-nice-and-renice-and-every-exec-after-the-first-one-of-a-boot-works-again-at-64-bit-where-a-thread-stands-in-proc-kernel-0377-voci-143-and-144--tested-in-qemu)
- [Icons in the file manager: big and small icon views, a crystal icon for every type of file, new types from Impostazioni (filemgr 0.019, exwin.so 0.039, pm 0.035, voce 145) — tested in QEMU](#icons-in-the-file-manager-big-and-small-icon-views-a-crystal-icon-for-every-type-of-file-new-types-from-impostazioni-filemgr-0019-exwinso-0039-pm-0035-voce-145--tested-in-qemu)
- [The mouse pointer at 48 pixels on large screens or by choice (wserver 0.024, exwin.so 0.039, pm 0.035, voce 139) — tested in QEMU](#the-mouse-pointer-at-48-pixels-on-large-screens-or-by-choice-wserver-0024-exwinso-0039-pm-0035-voce-139--tested-in-qemu)
- [The boot log on disk, and /tmp in RAM on the live CD (dmesg 0.004, hwconfig 0.010, ramdisk.drv 0.003) — tested in QEMU](#the-boot-log-on-disk-and-tmp-in-ram-on-the-live-cd-dmesg-0004-hwconfig-0010-ramdiskdrv-0003--tested-in-qemu)
- [Smaller things: labels that stay in their box, a folder of the tree that opens under dragged files, Indietro and Avanti in the file manager (exwin.so 0.039, filemgr 0.019, voci 119, 127, 128) — tested in QEMU](#smaller-things-labels-that-stay-in-their-box-a-folder-of-the-tree-that-opens-under-dragged-files-indietro-and-avanti-in-the-file-manager-exwinso-0039-filemgr-0019-voci-119-127-128--tested-in-qemu)
- [Selecting with a rectangle, the folder that lights up under dragged files, and a tool bar in the file manager (filemgr 0.019, exwin.so 0.038, voci 127, 128, 129) — tested in QEMU](#selecting-with-a-rectangle-the-folder-that-lights-up-under-dragged-files-and-a-tool-bar-in-the-file-manager-filemgr-0019-exwinso-0038-voci-127-128-129--tested-in-qemu)
- [Esegui and Esegui nella shell in the file manager: a program or a script runs from the right button, alone or in a Terminale that stays open (filemgr 0.018, term 0.003, exwin.so 0.037, voce 146) — tested in QEMU](#esegui-and-esegui-nella-shell-in-the-file-manager-a-program-or-a-script-runs-from-the-right-button-alone-or-in-a-terminale-that-stays-open-filemgr-0018-term-0003-exwinso-0037-voce-146--tested-in-qemu)
- [EXCell, FreeCell for EX-OS, and a celebration at the end of every won game (exklondike 0.002, exspider 0.002, voce 147) — tested in QEMU](#excell-freecell-for-ex-os-and-a-celebration-at-the-end-of-every-won-game-exklondike-0002-exspider-0002-voce-147--tested-in-qemu)
- [Python gets decimal, readline, uuid and dbm; five shared libraries more (mpdecimal, readline, gdbm, libuuid, libintl) — tested in QEMU](#python-gets-decimal-readline-uuid-and-dbm-five-shared-libraries-more-mpdecimal-readline-gdbm-libuuid-libintl--tested-in-qemu)
- [The boot no longer stops on an empty or silent CD drive (kernel 0.376) — tested in QEMU](#the-boot-no-longer-stops-on-an-empty-or-silent-cd-drive-kernel-0376--tested-in-qemu)
- [The Start menu as a tree (pm 0.034, netupdate 0.057, voce 140) — tested in QEMU and on the test PC](#the-start-menu-as-a-tree-pm-0034-netupdate-0057-voce-140--tested-in-qemu-and-on-the-test-pc)
- [Windows resizable from every side (wserver 0.023, exwin.so 0.036, voce 142) — tested in QEMU](#windows-resizable-from-every-side-wserver-0023-exwinso-0036-voce-142--tested-in-qemu)
- [The tree: branching items like the Start menu, with folders, icons and drag and drop (exwin.so 0.035, voce 140) — tested in QEMU](#the-tree-branching-items-like-the-start-menu-with-folders-icons-and-drag-and-drop-exwinso-0035-voce-140--tested-in-qemu)
- [Grids connect to MariaDB and to CSV files, the password outside the program (exdb.so, voce 141) — tested in QEMU](#grids-connect-to-mariadb-and-to-csv-files-the-password-outside-the-program-exdbso-voce-141--tested-in-qemu)
- [The grid: rows and columns like a spreadsheet in desktop programs and in exide (exwin.so 0.034, exide 0.031, voce 141) — tested in QEMU](#the-grid-rows-and-columns-like-a-spreadsheet-in-desktop-programs-and-in-exide-exwinso-0034-exide-0031-voce-141--tested-in-qemu)
- [A driver that execs gives the hardware back; port windows have no fixed number any more (kernel 0.375) — tested in QEMU](#a-driver-that-execs-gives-the-hardware-back-port-windows-have-no-fixed-number-any-more-kernel-0375--tested-in-qemu)
- [Gmail login in Exbird opens in the browser: web addresses go to the chosen program, Exilla when installed (netupdate 0.055) — to be tested](#gmail-login-in-exbird-opens-in-the-browser-web-addresses-go-to-the-chosen-program-exilla-when-installed-netupdate-0055--to-be-tested)
- [res_query and /lib/libresolv.so.2: DNS records beyond addresses (MX, SRV, TXT), Exbird's account wizard no longer spins forever — tested in QEMU](#res_query-and-liblibresolvso2-dns-records-beyond-addresses-mx-srv-txt-exbirds-account-wizard-no-longer-spins-forever--tested-in-qemu)
- [Exbird, the mail program: Thunderbird for EX-OS under its own name, installed apart (voce 137) — tested in QEMU and on the PC](#exbird-the-mail-program-thunderbird-for-ex-os-under-its-own-name-installed-apart-voce-137--tested-in-qemu-and-on-the-pc)
- [Crystal mouse pointers: a text beam over text, an hourglass while a program loads (wserver 0.022, exwin.so 0.032, attesa 0.007, voce 139) — tested in QEMU](#crystal-mouse-pointers-a-text-beam-over-text-an-hourglass-while-a-program-loads-wserver-0022-exwinso-0032-attesa-0007-voce-139--tested-in-qemu)
- [VLC from the menu opens its own window with its menus; desktop programs know the text is UTF-8 (vlcapri 0.002, exwin 0.003, voce 138) — tested on the test PC](#vlc-from-the-menu-opens-its-own-window-with-its-menus-desktop-programs-know-the-text-is-utf-8-vlcapri-0002-exwin-0003-voce-138--tested-on-the-test-pc)
- [One card, one driver: a second program no longer resets a card already in use (kernel 0.374, e1000 0.007, ne2k 0.006, pcnet 0.006, nforce 0.018, rtl8169 0.007, sis900 0.022) — tested in QEMU](#one-card-one-driver-a-second-program-no-longer-resets-a-card-already-in-use-kernel-0374-e1000-0007-ne2k-0006-pcnet-0006-nforce-0018-rtl8169-0007-sis900-0022--tested-in-qemu)
- [A new kernel is written in one piece: a write takes a free run in any group before the holes (ext4.mod 0.011, voce 134) — tested in QEMU](#a-new-kernel-is-written-in-one-piece-a-write-takes-a-free-run-in-any-group-before-the-holes-ext4mod-0011-voce-134--tested-in-qemu)
- [Copy and paste between all programs, Exilla and Thunderbird included; the open/save dialog takes a name with one click and starts in your folder (wserver 0.021, exwin.so 0.030, exide 0.030, voce 135) — tested in QEMU](#copy-and-paste-between-all-programs-exilla-and-thunderbird-included-the-opensave-dialog-takes-a-name-with-one-click-and-starts-in-your-folder-wserver-0021-exwinso-0030-exide-0030-voce-135--tested-in-qemu)
- [Programs find more of what Linux gives them: file dates, ppoll, network interfaces, the filesystem type (kernel 0.373, voci 103 and 85) — tested in QEMU](#programs-find-more-of-what-linux-gives-them-file-dates-ppoll-network-interfaces-the-filesystem-type-kernel-0373-voci-103-and-85--tested-in-qemu)
- [Semaphores between processes and inotify: Qt's QSystemSemaphore, QSharedMemory and QFileSystemWatcher work (kernel 0.373, voce 85) — tested in QEMU](#semaphores-between-processes-and-inotify-qts-qsystemsemaphore-qsharedmemory-and-qfilesystemwatcher-work-kernel-0373-voce-85--tested-in-qemu)
- [Logging into the Firefox account works: localStorage and indexedDB have their space (kernel 0.372, voce 131) — tested in QEMU](#logging-into-the-firefox-account-works-localstorage-and-indexeddb-have-their-space-kernel-0372-voce-131--tested-in-qemu)
- [Names resolve at the first try: a lost DNS answer is asked again (libc, voce 132) — tested in QEMU](#names-resolve-at-the-first-try-a-lost-dns-answer-is-asked-again-libc-voce-132--tested-in-qemu)
- [Programs keep their folders in the user's profile, not in / (sh 0.018, exilla 0.009, voce 132) — tested in QEMU](#programs-keep-their-folders-in-the-users-profile-not-in--sh-0018-exilla-0009-voce-132--tested-in-qemu)
- [Writing on a fragmented ext2/3/4 disk costs fewer disk commands (kernel 0.372, ext4.mod 0.009, voce 123) — tested in QEMU](#writing-on-a-fragmented-ext234-disk-costs-fewer-disk-commands-kernel-0372-ext4mod-0009-voce-123--tested-in-qemu)
- [Every program starts in the user's folder (exwin, pm 0.033, filemgr 0.017, voce 124) — tested in QEMU](#every-program-starts-in-the-users-folder-exwin-pm-0033-filemgr-0017-voce-124--tested-in-qemu)
- [The shell has history and line editing in the Terminal and over telnet too (sh 0.017, exwin.so 0.029, voce 125) — tested in QEMU](#the-shell-has-history-and-line-editing-in-the-terminal-and-over-telnet-too-sh-0017-exwinso-0029-voce-125--tested-in-qemu)
- [The file manager opens a shell in the folder shown (filemgr 0.017, voce 126) — tested in QEMU](#the-file-manager-opens-a-shell-in-the-folder-shown-filemgr-0017-voce-126--tested-in-qemu)
- [The Start menu has rows with the icon in a small button and the name beside it, and a triangle on the groups (exwin.so 0.029 menuitem, pm 0.032, voce 122) — tested in QEMU](#the-start-menu-has-rows-with-the-icon-in-a-small-button-and-the-name-beside-it-and-a-triangle-on-the-groups-exwinso-0029-menuitem-pm-0032-voce-122--tested-in-qemu)
- [Firefox goes full screen, YouTube included: wserver takes the frame off an open window (wserver 0.020, exwin.so 0.028, voce 121) — tested in QEMU and on the test PC](#firefox-goes-full-screen-youtube-included-wserver-takes-the-frame-off-an-open-window-wserver-0020-exwinso-0028-voce-121--tested-in-qemu-and-on-the-test-pc)
- [Firefox starts sooner: libraries and omni.ja are read when needed, symbols through hash tables, no more freezes at start (kernel 0.371, voce 120) — tested in QEMU and on the test PC](#firefox-starts-sooner-libraries-and-omnija-are-read-when-needed-symbols-through-hash-tables-no-more-freezes-at-start-kernel-0371-voce-120--tested-in-qemu-and-on-the-test-pc)
- [The file manager hides dot files and extensions on request, and dragged rows show a sheet beside the pointer (filemgr 0.016, exwin.so 0.027, voce 114) — tested in QEMU](#the-file-manager-hides-dot-files-and-extensions-on-request-and-dragged-rows-show-a-sheet-beside-the-pointer-filemgr-0016-exwinso-0027-voce-114--tested-in-qemu)
- [Exilla plays video and sound again with several processes, YouTube included (exos-media.js) — tested in QEMU](#exilla-plays-video-and-sound-again-with-several-processes-youtube-included-exos-mediajs--tested-in-qemu)
- [ExWin has a screen saver: a text or a circle after the minutes chosen, the screen switched off by dpms.drv (salvaschermo 0.001, pm 0.031, voce 116) — tested in QEMU](#exwin-has-a-screen-saver-a-text-or-a-circle-after-the-minutes-chosen-the-screen-switched-off-by-dpmsdrv-salvaschermo-0001-pm-0031-voce-116--tested-in-qemu)
- [Firefox with many processes takes half the memory and no longer closes with three tabs (kernel 0.368-0.370) — tested in QEMU](#firefox-with-many-processes-takes-half-the-memory-and-no-longer-closes-with-three-tabs-kernel-0368-0370--tested-in-qemu)
- [ExWin wears the classic theme: warmer panels, two-ring relief, shaded buttons (exwin.so 0.026, wserver 0.019) — tested in QEMU](#exwin-wears-the-classic-theme-warmer-panels-two-ring-relief-shaded-buttons-exwinso-0026-wserver-0019--tested-in-qemu)
- [Kernel 0.367 and the network: su, terminals, shared memory and the kernel log have an owner; signed updates; sshd, TCP and DNS against blind attacks — tested in QEMU](#kernel-0367-and-the-network-su-terminals-shared-memory-and-the-kernel-log-have-an-owner-signed-updates-sshd-tcp-and-dns-against-blind-attacks--tested-in-qemu)
- [exeditor saves without destroying the file, exide chooses more controls at once, EXBrowser cookies as today's browsers, USB sticks refuse short transfers — tested in QEMU](#exeditor-saves-without-destroying-the-file-exide-chooses-more-controls-at-once-exbrowser-cookies-as-todays-browsers-usb-sticks-refuse-short-transfers--tested-in-qemu)
- [Firefox's frozen shared memory is read-only for real (kernel 0.366, voce 115) — tested in QEMU](#firefoxs-frozen-shared-memory-is-read-only-for-real-kernel-0366-voce-115--tested-in-qemu)
- [How long the file lock waits for the disk (kernel 0.364-0.365, voce 117) — tested in QEMU and on the test PC](#how-long-the-file-lock-waits-for-the-disk-kernel-0364-0365-voce-117--tested-in-qemu-and-on-the-test-pc)
- [Mounting over an empty folder (kernel 0.363) — tested in QEMU and on the test PC](#mounting-over-an-empty-folder-kernel-0363--tested-in-qemu-and-on-the-test-pc)
- [Disks in PIO no longer stop the system; optical drives on AHCI (kernel 0.362, voce 117) — tested in QEMU and on the test PC](#disks-in-pio-no-longer-stop-the-system-optical-drives-on-ahci-kernel-0362-voce-117--tested-in-qemu-and-on-the-test-pc)
- [Firefox uses the programs of the system: Show in folder, the program of each file type, the ExWin file dialog (exwin 0.024, pm 0.030, kernel 0.361, voce 118) — tested in QEMU](#firefox-uses-the-programs-of-the-system-show-in-folder-the-program-of-each-file-type-the-exwin-file-dialog-exwin-0024-pm-0030-kernel-0361-voce-118--tested-in-qemu)
- [Loading a big program no longer freezes the mouse and the rest of the system (kernel 0.360, voce 117) — tested in QEMU](#loading-a-big-program-no-longer-freezes-the-mouse-and-the-rest-of-the-system-kernel-0360-voce-117--tested-in-qemu)
- [Keyboard, mouse, sound and screen belong to who sits at the console; ports under 1024 to root (kernel 0.359, voce 111 step 4b) — tested in QEMU](#keyboard-mouse-sound-and-screen-belong-to-who-sits-at-the-console-ports-under-1024-to-root-kernel-0359-voce-111-step-4b--tested-in-qemu)
- [Firefox with more processes, as on Linux: unix socket pairs, descriptors that travel, memory that is a descriptor (kernel 0.358, exilla 0.008, voce 115) — tested in QEMU](#firefox-with-more-processes-as-on-linux-unix-socket-pairs-descriptors-that-travel-memory-that-is-a-descriptor-kernel-0358-exilla-0008-voce-115--tested-in-qemu)
- [At a crash the kernel writes who called: up to 48 callers from the stack (kernel 0.357) — tested in QEMU](#at-a-crash-the-kernel-writes-who-called-up-to-48-callers-from-the-stack-kernel-0357--tested-in-qemu)
- [Firefox no longer closes on pages full of images: fcntl F_DUPFD_CLOEXEC copies a shared memory descriptor — to be tested on the test PC](#firefox-no-longer-closes-on-pages-full-of-images-fcntl-f_dupfd_cloexec-copies-a-shared-memory-descriptor--to-be-tested-on-the-test-pc)
- [The sender of every message is stamped by the kernel; only root uses the network card (kernel 0.356, voce 111 step 4) — tested in QEMU and on the test PC](#the-sender-of-every-message-is-stamped-by-the-kernel-only-root-uses-the-network-card-kernel-0356-voce-111-step-4--tested-in-qemu-and-on-the-test-pc)
- [Users really apart: a closed folder is closed, /tmp has the sticky bit (kernel 0.355, voce 111) — tested in QEMU and on the test PC](#users-really-apart-a-closed-folder-is-closed-tmp-has-the-sticky-bit-kernel-0355-voce-111--tested-in-qemu-and-on-the-test-pc)
- [The third-party clones stay in MEGA and are put back by the scripts (tools/ripara-cloni.sh) — tested on this PC](#the-third-party-clones-stay-in-mega-and-are-put-back-by-the-scripts-toolsripara-clonish--tested-on-this-pc)
- [The build's own trees live outside the source tree, in ~/ex_os (tools/fuori.sh) — tested on this PC](#the-builds-own-trees-live-outside-the-source-tree-in-ex_os-toolsfuorish--tested-on-this-pc)
- [Firefox on /lib/ld-exos.so: AAC and H.264 play again (voce 105) — tested in QEMU](#firefox-on-libld-exosso-aac-and-h264-play-again-voce-105--tested-in-qemu)
- [Two threads no longer get the same descriptor, SQLite no longer says disk I/O error (kernel 0.354) — tested in QEMU](#two-threads-no-longer-get-the-same-descriptor-sqlite-no-longer-says-disk-io-error-kernel-0354--tested-in-qemu)
- [Impostazioni > Applicazioni: the program of every type of file and address (pm 0.029, exwin 0.023, voce 109) — tested in QEMU](#impostazioni--applicazioni-the-program-of-every-type-of-file-and-address-pm-0029-exwin-0023-voce-109--tested-in-qemu)
- [VLC plays the video inside its window: child windows in ExWin (wserver 0.016, voce 105 step 5) — tested in QEMU](#vlc-plays-the-video-inside-its-window-child-windows-in-exwin-wserver-0016-voce-105-step-5--tested-in-qemu)
- [A command line up to 32 KB, at the console and over telnet (kernel 0.353, sh 0.014, kbd.drv) — tested in QEMU and on the test PC](#a-command-line-up-to-32-kb-at-the-console-and-over-telnet-kernel-0353-sh-0014-kbddrv--tested-in-qemu-and-on-the-test-pc)
- [netupdate 0.051 and 0.052: avvio and sistema are always looked at — tested in QEMU and on the test PC](#netupdate-0051-and-0052-avvio-and-sistema-are-always-looked-at--tested-in-qemu-and-on-the-test-pc)
- [Kernel 0.352: at 64 bit the system calls run with interrupts on — tested in QEMU and on the test PC](#kernel-0352-at-64-bit-the-system-calls-run-with-interrupts-on--tested-in-qemu-and-on-the-test-pc)
- [exide compiles at 64 bit too (exide 0.027) — tested in QEMU and on the test PC](#exide-compiles-at-64-bit-too-exide-0027--tested-in-qemu-and-on-the-test-pc)
- [VLC as on Linux: libvlc.so, libvlccore.so and every plugin a .so opened with dlopen (voce 105, step 4) — tested in QEMU and on the test PC](#vlc-as-on-linux-libvlcso-libvlccoreso-and-every-plugin-a-so-opened-with-dlopen-voce-105-step-4--tested-in-qemu-and-on-the-test-pc)
- [The archive by application: netupdate brings only what changed, ExPackage has Update and Upgrade (netupdate 0.050, expackage 0.002, voci 106 and 107) — tested in QEMU and on the test PC](#the-archive-by-application-netupdate-brings-only-what-changed-expackage-has-update-and-upgrade-netupdate-0050-expackage-0002-voci-106-and-107--tested-in-qemu-and-on-the-test-pc)
- [Every program on /lib/ld-exos.so, the EX-OS libraries are real .so files (kernel 0.351, voce 105) — tested in QEMU](#every-program-on-libld-exosso-the-ex-os-libraries-are-real-so-files-kernel-0351-voce-105--tested-in-qemu)
- [The shared libc: /lib/ld-exos.so, and the kernel starts the interpreter (kernel 0.350, voce 105) — tested in QEMU](#the-shared-libc-libld-exosso-and-the-kernel-starts-the-interpreter-kernel-0350-voce-105--tested-in-qemu)
- [pthread_cancel stops a thread that waits, FD_CLOEXEC closes at exec, posix_spawn (kernel 0.349, ip.drv 0.027, voce 105) — tested in QEMU](#pthread_cancel-stops-a-thread-that-waits-fd_cloexec-closes-at-exec-posix_spawn-kernel-0349-ipdrv-0027-voce-105--tested-in-qemu)
- [Qt 5 on EX-OS, and VLC with its menus (tools/qt5-exos, kernel 0.348, voce 85) — tested in QEMU](#qt-5-on-ex-os-and-vlc-with-its-menus-toolsqt5-exos-kernel-0348-voce-85--tested-in-qemu)
- [GNU nano 9.3 (tools/nano-exos) — tested in QEMU](#gnu-nano-93-toolsnano-exos--tested-in-qemu)
- [The fixed ceilings that were left go (kernel 0.347, voce 35) — tested in QEMU](#the-fixed-ceilings-that-were-left-go-kernel-0347-voce-35--tested-in-qemu)
- [A signal cuts a wait on a socket short (kernel 0.346, ip.drv 0.026, voce 37) — tested in QEMU and on the bench PC](#a-signal-cuts-a-wait-on-a-socket-short-kernel-0346-ipdrv-0026-voce-37--tested-in-qemu-and-on-the-bench-pc)
- [The bench PC's switch-off: what its BIOS does first (voce 102, under way)](#the-bench-pcs-switch-off-what-its-bios-does-first-voce-102-under-way)
- [Every driver has -install and -remove (voce 24) — tested in QEMU](#every-driver-has--install-and--remove-voce-24--tested-in-qemu)
- [A telnet session takes away what it started (telnetd 0.016, voci 21 and 100) — tested in QEMU and on the bench PC](#a-telnet-session-takes-away-what-it-started-telnetd-0016-voci-21-and-100--tested-in-qemu-and-on-the-bench-pc)
- [ATA: a failed FLUSH CACHE is tried again, BSY and DMA wait 30 s (kernel 0.345, voci 40 and 70) — tested in QEMU and on the bench PC](#ata-a-failed-flush-cache-is-tried-again-bsy-and-dma-wait-30-s-kernel-0345-voci-40-and-70--tested-in-qemu-and-on-the-bench-pc)
- [`cachedisco` in kernel.cfg counts (kernel 0.344, voce 27) — tested in QEMU and on the bench PC](#cachedisco-in-kernelcfg-counts-kernel-0344-voce-27--tested-in-qemu-and-on-the-bench-pc)
- [netupdate tries a failed boot map again (netupdate 0.049, voci 60, 49, 47) — tested in QEMU](#netupdate-tries-a-failed-boot-map-again-netupdate-0049-voci-60-49-47--tested-in-qemu)
- [Exilla: the first tab's address bar works from the second start on (voce 73) — tested in QEMU, package to be published](#exilla-the-first-tabs-address-bar-works-from-the-second-start-on-voce-73--tested-in-qemu-package-to-be-published)
- [telnetd serves several sessions at once (telnetd 0.015, voce 62) — tested in QEMU and on the bench PC](#telnetd-serves-several-sessions-at-once-telnetd-0015-voce-62--tested-in-qemu-and-on-the-bench-pc)
- [No ceiling on mounted volumes (kernel 0.343, mount 0.005, automount 0.005, voce 50) — tested in QEMU, runs on the bench PC](#no-ceiling-on-mounted-volumes-kernel-0343-mount-0005-automount-0005-voce-50--tested-in-qemu-runs-on-the-bench-pc)
- [cpufreq reads the two pairs a Core 2 declares, and writes nothing (kernel 0.342, voce 78) — tested on the bench PC](#cpufreq-reads-the-two-pairs-a-core-2-declares-and-writes-nothing-kernel-0342-voce-78--tested-on-the-bench-pc)
- [ExEditor prints, shows the print preview, and has a bar and a ruler for text files too (ExEditor 0.009, exwin.so 0.022, lpt.drv 0.004, voce 81) — tested in QEMU](#exeditor-prints-shows-the-print-preview-and-has-a-bar-and-a-ruler-for-text-files-too-exeditor-0009-exwinso-0022-lptdrv-0004-voce-81--tested-in-qemu)
- [lpt.drv finds the PCI parallel cards (lpt.drv 0.003, voce 98) — tested](#lptdrv-finds-the-pci-parallel-cards-lptdrv-0003-voce-98--tested)
- [munmap can no longer stop the machine (kernel 0.341)](#munmap-can-no-longer-stop-the-machine-kernel-0341)
- [Programs get the real universal time: EX-OS knows its time zone (kernel 0.340)](#programs-get-the-real-universal-time-ex-os-knows-its-time-zone-kernel-0340)
- [stat() tells the real permissions, owner, links and times, and files written on FAT have their date (kernel 0.339)](#stat-tells-the-real-permissions-owner-links-and-times-and-files-written-on-fat-have-their-date-kernel-0339)
- [Sleeps that last what they ask, a timer that looks only when needed, processes found by PID at once, CDs read three times faster, a program that exits while its threads read no longer stops the files (kernel 0.334-0.338, analisi_kernel voci 6, 21, 22, 24, 27, 28, 75)](#sleeps-that-last-what-they-ask-a-timer-that-looks-only-when-needed-processes-found-by-pid-at-once-cds-read-three-times-faster-a-program-that-exits-while-its-threads-read-no-longer-stops-the-files-kernel-0334-0338-analisi_kernel-voci-6-21-22-24-27-28-75)
- [Less useless disk work: ext2, the ext4 journal, AHCI and FAT (kernel 0.333, ext4.mod 0.006, analisi_kernel voci 56, 63, 73, 74, 75)](#less-useless-disk-work-ext2-the-ext4-journal-ahci-and-fat-kernel-0333-ext4mod-0006-analisi_kernel-voci-56-63-73-74-75)
- [A paste into telnet or ssh is no longer cut, floppy files opened twice, a real random generator (kernel 0.332, telnetd 0.014, sshd 0.002, analisi_kernel voci 53, 55, 67, 70)](#a-paste-into-telnet-or-ssh-is-no-longer-cut-floppy-files-opened-twice-a-real-random-generator-kernel-0332-telnetd-0014-sshd-0002-analisi_kernel-voci-53-55-67-70)
- [A bad pointer kills the program, not the machine, and twenty more kernel holes closed (kernel 0.331, analisi_kernel)](#a-bad-pointer-kills-the-program-not-the-machine-and-twenty-more-kernel-holes-closed-kernel-0331-analisi_kernel)
- [An ordinary user can no longer read or write the kernel, nor write a file opened for reading (kernel 0.330, analisi_kernel voci 1-4 and 46)](#an-ordinary-user-can-no-longer-read-or-write-the-kernel-nor-write-a-file-opened-for-reading-kernel-0330-analisi_kernel-voci-1-4-and-46)
- [The GeForce 210 with its 2D engine, a driver for the NV4x, and `shutdown -r` that reboots (kernel 0.327-0.329, nv50.drv 0.011, nv40.drv 0.005, sh 0.012, voce 99)](#the-geforce-210-with-its-2d-engine-a-driver-for-the-nv4x-and-shutdown--r-that-reboots-kernel-0327-0329-nv50drv-0011-nv40drv-0005-sh-0012-voce-99)
- [A script and its background child no longer wipe each other's lines (kernel 0.326, sh 0.011, voce 94), and `mount` shows /proc as proc (kernel 0.325, mount 0.004, voce 93)](#a-script-and-its-background-child-no-longer-wipe-each-others-lines-kernel-0326-sh-0011-voce-94-and-mount-shows-proc-as-proc-kernel-0325-mount-0004-voce-93)
- [No edge lost with two processors, and the parallel port without system calls (kernel 0.324, lpt.drv 0.002, voce 98)](#no-edge-lost-with-two-processors-and-the-parallel-port-without-system-calls-kernel-0324-lptdrv-0002-voce-98)
- [One driver for the parallel port (kernel 0.323, lpt.drv 0.001, voce 98)](#one-driver-for-the-parallel-port-kernel-0323-lptdrv-0001-voce-98)
- [Exilla writes Chinese, Japanese and Korean (package font-cjk, netupdate 0.047)](#exilla-writes-chinese-japanese-and-korean-package-font-cjk-netupdate-0047)
- [Two processors no longer stop the disk for good (kernel 0.322)](#two-processors-no-longer-stop-the-disk-for-good-kernel-0322)
- [Sending is no longer held to 4 KB, and TCP has congestion control (ip.drv 0.024, ipcfg 0.006)](#sending-is-no-longer-held-to-4-kb-and-tcp-has-congestion-control-ipdrv-0024-ipcfg-0006)
- [The CPU frequency follows the load (kernel 0.311, cpufreq.drv 0.001)](#the-cpu-frequency-follows-the-load-kernel-0311-cpufreqdrv-0001)
- [C++ as shared objects, and a loader with no fixed number of libraries (voce 85, the way to Qt 5)](#c-as-shared-objects-and-a-loader-with-no-fixed-number-of-libraries-voce-85-the-way-to-qt-5)
- [VLC is in the start menu (vlcapri 0.001, voce 79)](#vlc-is-in-the-start-menu-vlcapri-0001-voce-79)
- [The screen switches off when nobody uses it (kernel 0.312, dpms.drv 0.002, voce 78 b)](#the-screen-switches-off-when-nobody-uses-it-kernel-0312-dpmsdrv-0002-voce-78-b)
- [The laptop's sound starts by itself, and ls lists every name (audio 0.005, ls 0.003)](#the-laptops-sound-starts-by-itself-and-ls-lists-every-name-audio-0005-ls-0003)
- [The boot sector no longer goes back to the old kernel after an update (netupdate 0.043, voce 75)](#the-boot-sector-no-longer-goes-back-to-the-old-kernel-after-an-update-netupdate-0043-voce-75)
- [netupdate brings the new files of installed packages, and VLC finds its libraries (netupdate 0.042)](#netupdate-brings-the-new-files-of-installed-packages-and-vlc-finds-its-libraries-netupdate-0042)
- [ExPackage, and netupdate reads the whole catalogue (netupdate 0.041, expackage 0.001)](#expackage-and-netupdate-reads-the-whole-catalogue-netupdate-0041-expackage-0001)
- [Third-party libraries are shared objects, and programs load them at start](#third-party-libraries-are-shared-objects-and-programs-load-them-at-start)
- [Audio and video: the codecs, VLC, and three faults that kept every player silent (ac97.drv 0.003, hdaudio.drv 0.006, sb.drv 0.002, es1371.drv 0.002)](#audio-and-video-the-codecs-vlc-and-three-faults-that-kept-every-player-silent-ac97drv-0003-hdaudiodrv-0006-sbdrv-0002-es1371drv-0002)
- [Dead drivers no longer write into other programs (kernel 0.309 and 0.310, chkdsk 0.004)](#dead-drivers-no-longer-write-into-other-programs-kernel-0309-and-0310-chkdsk-0004)
- [A disk error is an error (kernel 0.308, date 0.004, netupdate 0.040)](#a-disk-error-is-an-error-kernel-0308-date-0004-netupdate-0040)
- [Fewer FLUSH: the journal does not commit at every operation (kernel 0.307)](#fewer-flush-the-journal-does-not-commit-at-every-operation-kernel-0307)
- [Disk read cache (kernel 0.304)](#disk-read-cache-kernel-0304)
- [Disk counters (kernel 0.303, disk 0.003, /proc/disco)](#disk-counters-kernel-0303-disk-0003-procdisco)
- [reboot, halt and poweroff unmount the volumes (kernel 0.302) — tested in QEMU at 32 and 64 bit](#reboot-halt-and-poweroff-unmount-the-volumes-kernel-0302--tested-in-qemu-at-32-and-64-bit)
- [A stale module no longer locks the disk; netupdate retries (kernel 0.293, netupdate 0.038, install 0.011, hwconfig 0.009, nv50.drv 0.009) — tested in QEMU, to be tested on real hardware](#a-stale-module-no-longer-locks-the-disk-netupdate-retries-kernel-0293-netupdate-0038-install-0011-hwconfig-0009-nv50drv-0009--tested-in-qemu-to-be-tested-on-real-hardware)
- [ext3 and ext4 in the tools too (kernel 0.292, mkfs 0.002, chkdsk 0.003) — tested in QEMU, to be tested on real hardware](#ext3-and-ext4-in-the-tools-too-kernel-0292-mkfs-0002-chkdsk-0003--tested-in-qemu-to-be-tested-on-real-hardware)
- [Real file locks (kernel 0.291) — tested in QEMU, Firefox still to be relinked](#real-file-locks-kernel-0291--tested-in-qemu-firefox-still-to-be-relinked)
- [The clock comes from the network at every boot (date 0.003) — tested in QEMU](#the-clock-comes-from-the-network-at-every-boot-date-0003--tested-in-qemu)
- [Deleting a folder no longer stops at the first error (filemgr 0.015) — tested in QEMU](#deleting-a-folder-no-longer-stops-at-the-first-error-filemgr-0015--tested-in-qemu)
- [/proc in the base system (kernel 0.290, /bin/readlink) — tested in QEMU](#proc-in-the-base-system-kernel-0290-binreadlink--tested-in-qemu)
- [grep (/bin/grep) — tested](#grep-bingrep--tested)
- [Third-party sources against the official ones (tools/aggiorna-sorgenti.sh) — tested without a new version](#third-party-sources-against-the-official-ones-toolsaggiorna-sorgentish--tested-without-a-new-version)
- [The Firefox sources from the latest release (tools/exilla/sorgenti.sh) — tested on Firefox 160.0.1](#the-firefox-sources-from-the-latest-release-toolsexillasorgentish--tested-on-firefox-16001)
- [The Stamp key saves the screen to a PNG (kbd.drv 0.008, wserver 0.015, pm 0.026, /bin/cattura) — tested in QEMU](#the-stamp-key-saves-the-screen-to-a-png-kbddrv-0008-wserver-0015-pm-0026-bincattura--tested-in-qemu)
- [Network rings sized from the RAM on every driver (e1000.drv 0.005, nforce.drv 0.015, rtl8169.drv 0.004, pcnet.drv 0.004, sis900.drv 0.020, ne2k.drv 0.004, ar5k.drv 0.004) — e1000, pcnet and ne2k tested in QEMU; nforce, rtl8169, sis900 and ar5k **to be tested**](#network-rings-sized-from-the-ram-on-every-driver-e1000drv-0005-nforcedrv-0015-rtl8169drv-0004-pcnetdrv-0004-sis900drv-0020-ne2kdrv-0004-ar5kdrv-0004--e1000-pcnet-and-ne2k-tested-in-qemu-nforce-rtl8169-sis900-and-ar5k-to-be-tested)
- [A new keyboard in ExWin: accented letters, presses and releases (kbd.drv 0.007, wserver 0.014, exwin.so 0.021) — tested in QEMU](#a-new-keyboard-in-exwin-accented-letters-presses-and-releases-kbddrv-0007-wserver-0014-exwinso-0021--tested-in-qemu)
- [ExWin without fixed ceilings: windows, list, objects (kernel 0.289, wserver 0.013, exwin.so 0.020) — tested in QEMU](#exwin-without-fixed-ceilings-windows-list-objects-kernel-0289-wserver-0013-exwinso-0020--tested-in-qemu)
- [PHP 8.5 with PDO inside Apache, and 2048 clients for 10 minutes (kernel 0.286)](#php-85-with-pdo-inside-apache-and-2048-clients-for-10-minutes-kernel-0286)
- [A real fsync, and on a par with Linux (kernel 0.284-0.285)](#a-real-fsync-and-on-a-par-with-linux-kernel-0284-0285)
- [No fixed ceilings, and Apache 2.4 (kernel 0.281-0.283, ip.drv 0.017-0.019)](#no-fixed-ceilings-and-apache-24-kernel-0281-0283-ipdrv-0017-0019)
- [1024 connections to MariaDB: epoll, a pool of threads, a fair mailbox (kernel 0.280, ip.drv 0.016)](#1024-connections-to-mariadb-epoll-a-pool-of-threads-a-fair-mailbox-kernel-0280-ipdrv-0016)
- [MariaDB 11.8 LTS runs in EX-OS (0.279)](#mariadb-118-lts-runs-in-ex-os-0279)
- [OpenSSL 4.1.0 with sockets and threads, and 127.0.0.1](#openssl-410-with-sockets-and-threads-and-127001)
- [Seven libraries as real EX-OS libraries: zlib, bzip2, xz, lz4, zstd, PCRE2, {fmt}](#seven-libraries-as-real-ex-os-libraries-zlib-bzip2-xz-lz4-zstd-pcre2-fmt)
- [ncurses 6.6: full-screen programs on the console and over telnet](#ncurses-66-full-screen-programs-on-the-console-and-over-telnet)
- [A real terminal: termios on the console and in telnet (0.279)](#a-real-terminal-termios-on-the-console-and-in-telnet-0279)
- [A telnet session that will not come back, and the screen of the integrated NVIDIA (0.278)](#a-telnet-session-that-will-not-come-back-and-the-screen-of-the-integrated-nvidia-0278)
- [Threads reading the same file: a real `pread` and locked streams (0.277)](#threads-reading-the-same-file-a-real-pread-and-locked-streams-0277)
- [Swap works (kernel 0.276) — tested in QEMU, still to be tested under pressure on real hardware](#swap-works-kernel-0276--tested-in-qemu-still-to-be-tested-under-pressure-on-real-hardware)
- [USB sticks are `/USB/USB0`, `/USB/USB1`... — tested in QEMU](#usb-sticks-are-usbusb0-usbusb1--tested-in-qemu)
- [The status bar: `extaskbar` (kernel 0.255) — tested in QEMU](#the-status-bar-extaskbar-kernel-0255--tested-in-qemu)
- [WiFi: the first real card, Atheros AR2425 (`ar5k.drv`) — tested](#wifi-the-first-real-card-atheros-ar2425-ar5kdrv--tested)
- [Libraries: a real dynamic loader, OpenSSL at 64 bit, iconv](#libraries-a-real-dynamic-loader-openssl-at-64-bit-iconv)
- [WiFi: the `wifi` command and the icon next to the clock (kernel 0.250)](#wifi-the-wifi-command-and-the-icon-next-to-the-clock-kernel-0250)
- [ExWin: every control can be hidden and switched off](#exwin-every-control-can-be-hidden-and-switched-off)
- [Installing without a CD drive: `make installa`, and the guide (kernel 0.240)](#installing-without-a-cd-drive-make-installa-and-the-guide-kernel-0240)
- [A real motherboard: SATA disk and NVIDIA network (kernel 0.239)](#a-real-motherboard-sata-disk-and-nvidia-network-kernel-0239)
- [More processors, stages 1 and 2 (kernel 0.237 and 0.238)](#more-processors-stages-1-and-2-kernel-0237-and-0238)
- [exide: miniatures, pointer, non-modal code; and tiscali.it opens](#exide-miniatures-pointer-non-modal-code-and-tiscaliit-opens)
- [Four games: EXKlondike, EXSpider, EXMajong, EXGO](#four-games-exklondike-exspider-exmajong-exgo)
- [The ExWin API is in English, and exide is consistent](#the-exwin-api-is-in-english-and-exide-is-consistent)
- [Firefox in an ExWin window](#firefox-in-an-exwin-window)
- [Firefox draws its first page inside EX-OS](#firefox-draws-its-first-page-inside-ex-os)
- [Kernel 0.228–0.236: what Firefox found](#kernel-02280236-what-firefox-found)
- [The floppy has room again](#the-floppy-has-room-again)
- [Selecting and copying text in EXBrowser](#selecting-and-copying-text-in-exbrowser)
- [The pointer over links](#the-pointer-over-links)
- [EXBrowser and Wikipedia](#exbrowser-and-wikipedia)
- [Progressive JPEG](#progressive-jpeg)
- [ExEditor, pop-up menus, tabs](#exeditor-pop-up-menus-tabs)
- [ExEditor writes RTF](#exeditor-writes-rtf)
- [exide](#exide)
- [Profile folders](#profile-folders)
- [toolinst](#toolinst)
- [`dlopen` and `dlsym`](#dlopen-and-dlsym)
- [POSIX shared memory](#posix-shared-memory)
- [The graphics no longer flicker](#the-graphics-no-longer-flicker)
- [Signals are really delivered, and there is `mprotect`](#signals-are-really-delivered-and-there-is-mprotect)
- [BSD sockets](#bsd-sockets)
- [Rust's `std` runs inside EX-OS](#rusts-std-runs-inside-ex-os)
- [The browser starts at 32 MB too](#the-browser-starts-at-32-mb-too)
- [ExJs has regular expressions](#exjs-has-regular-expressions)
- [Tabs: in the editor, in exide and in the browser](#tabs-in-the-editor-in-exide-and-in-the-browser)
- [ExJs reads today's JavaScript](#exjs-reads-todays-javascript)
- [ExJs: `throw`, `try`, `switch` and prototypes](#exjs-throw-try-switch-and-prototypes)
- [The right button, dragging, and file associations](#the-right-button-dragging-and-file-associations)
- [Pennello writes](#pennello-writes)
- [Pennello, the paint program](#pennello-the-paint-program)
- [EXBrowser lays out the page](#exbrowser-lays-out-the-page)
- [Searching Wikipedia](#searching-wikipedia)
- [Calctor as an adding machine](#calctor-as-an-adding-machine)
- [The mouse wheel](#the-mouse-wheel)
- [A fast mouse no longer freezes the desktop](#a-fast-mouse-no-longer-freezes-the-desktop)
- [gfedit: F5 and BASIC INPUT](#gfedit-f5-and-basic-input)
- [ExJs: `Date` and `valueOf`](#exjs-date-and-valueof)
- [ExJs: implicit `toString` and `join` without a limit](#exjs-implicit-tostring-and-join-without-a-limit)
- [Forms to local pages, and the image button](#forms-to-local-pages-and-the-image-button)
- [`onclick=` runs even without a `<script>`](#onclick-runs-even-without-a-script)
- [Animated GIFs move](#animated-gifs-move)
- [A click in a page's text box puts the caret there](#a-click-in-a-pages-text-box-puts-the-caret-there)
- [EXBrowser understands em, rem and %](#exbrowser-understands-em-rem-and-)
- [EXBrowser draws CSS borders, and padding](#exbrowser-draws-css-borders-and-padding)
- [Immagini, the picture viewer, and PNGs of every kind](#immagini-the-picture-viewer-and-pngs-of-every-kind)
- [Ctrl+C on the text console asks, then stops](#ctrlc-on-the-text-console-asks-then-stops)
- [Searching Wikipedia, and @media rules](#searching-wikipedia-and-media-rules)
- [Calctor, the calculator](#calctor-the-calculator)
- [The desktop: the profile folder, the drives, the log](#the-desktop-the-profile-folder-the-drives-the-log)
- [The editor finds and replaces](#the-editor-finds-and-replaces)
- [Archivi opens tar files, and the file manager renames](#archivi-opens-tar-files-and-the-file-manager-renames)
- [`runbas`: QBASIC programs run on their own](#runbas-qbasic-programs-run-on-their-own)
- [Program paths in a file](#program-paths-in-a-file)
- [HTTPS: from 23 to 28 sites out of 30 — AES-GCM, P-256 and TLS 1.2](#https-from-23-to-28-sites-out-of-30--aes-gcm-p-256-and-tls-12)
- [The Download window, in the toolkit](#the-download-window-in-the-toolkit)
- [EXBrowser asks "open or download", and Archivi takes directories](#exbrowser-asks-open-or-download-and-archivi-takes-directories)
- [Certificates: the chain stops at the first root, and more can be added](#certificates-the-chain-stops-at-the-first-root-and-more-can-be-added)
- [The browser is called EXBrowser](#the-browser-is-called-exbrowser)
- [Icons: a toolkit API, and the desktop menu that uses it](#icons-a-toolkit-api-and-the-desktop-menu-that-uses-it)
- [ZIP archives: one library, one command and one window](#zip-archives-one-library-one-command-and-one-window)
- [Archivi: a real table, and an archive that builds itself](#archivi-a-real-table-and-an-archive-that-builds-itself)
- [Minimize, and the taskbar of open programs](#minimize-and-the-taskbar-of-open-programs)
- [tar, gzip and gunzip](#tar-gzip-and-gunzip)
- [The login page no longer gets covered by the boot messages](#the-login-page-no-longer-gets-covered-by-the-boot-messages)
- [EX-IDE's new project picks where, and remembers it](#ex-ides-new-project-picks-where-and-remembers-it)
- [`wserver` uses the 2D engine where there is one, and draws itself where there is not](#wserver-uses-the-2d-engine-where-there-is-one-and-draws-itself-where-there-is-not)
- [The SiS 2D engine draws: 14x on screen-to-screen copies](#the-sis-2d-engine-draws-14x-on-screen-to-screen-copies)
- [The clock can be set: kernel 0.218 and `/bin/date`](#the-clock-can-be-set-kernel-0218-and-bindate)
- [A bare `ls` also says when and what](#a-bare-ls-also-says-when-and-what)
- [USB sticks get ejected, not yanked: `eject`](#usb-sticks-get-ejected-not-yanked-eject)
- [A remote session that goes neither deaf nor mute: `telnetd` 0.008](#a-remote-session-that-goes-neither-deaf-nor-mute-telnetd-0008)
- [A half-finished update must not leave a dead machine](#a-half-finished-update-must-not-leave-a-dead-machine)
- [Big files over lines that drop: resuming](#big-files-over-lines-that-drop-resuming)
- [`ftpswap`: a directory and an FTP server, kept in step](#ftpswap-a-directory-and-an-ftp-server-kept-in-step)
- [NASM on the tools CD, and the other syntax](#nasm-on-the-tools-cd-and-the-other-syntax)
- [A thread's stack grows on demand](#a-threads-stack-grows-on-demand)
- [The «Cerca» box, and two boxes in the same bar](#the-cerca-box-and-two-boxes-in-the-same-bar)
- [The working directory belongs to both (and the environment already did)](#the-working-directory-belongs-to-both-and-the-environment-already-did)
- [Stopping a thread means asking it to](#stopping-a-thread-means-asking-it-to)
- [Condition variables and semaphores, on top of the sleeping wait](#condition-variables-and-semaphores-on-top-of-the-sleeping-wait)
- [Threads: several flows inside the same program](#threads-several-flows-inside-the-same-program)
- [The editor shortcuts, and something I had written wrong](#the-editor-shortcuts-and-something-i-had-written-wrong)
- [Cut and paste: a control moves between forms](#cut-and-paste-a-control-moves-between-forms)
- [Redo: the same function with the two stacks swapped](#redo-the-same-function-with-the-two-stacks-swapped)
- [Search actually works, and no browser port was needed](#search-actually-works-and-no-browser-port-was-needed)
- [The layout leaves browser.c, and the proof is that you cannot see it](#the-layout-leaves-browserc-and-the-proof-is-that-you-cannot-see-it)
- [The EX-IDE manual becomes a page, with an index](#the-ex-ide-manual-becomes-a-page-with-an-index)
- [Anchors: a link that goes to a point in the page](#anchors-a-link-that-goes-to-a-point-in-the-page)
- [Undo: photograph everything, do not record what changed](#undo-photograph-everything-do-not-record-what-changed)
- [The handles can be pulled, and the manual actually explains](#the-handles-can-be-pulled-and-the-manual-actually-explains)
- [More than one window: the designer learns to count](#more-than-one-window-the-designer-learns-to-count)
- [Save as, Replace, and a name that lagged behind](#save-as-replace-and-a-name-that-lagged-behind)
- [Files and Directory: one new window, and one that did not need writing](#files-and-directory-one-new-window-and-one-that-did-not-need-writing)
- [The project card, and a rewrite that should not have happened](#the-project-card-and-a-rewrite-that-should-not-have-happened)
- [The compiler window: real GCC, inside EX-OS, from a drawing](#the-compiler-window-real-gcc-inside-ex-os-from-a-drawing)
- [Three defects found by using it, and none was where it seemed](#three-defects-found-by-using-it-and-none-was-where-it-seemed)
- [EX-IDE: draw a window, out comes C that runs](#ex-ide-draw-a-window-out-comes-c-that-runs)
- [Windows inside a window: the MDI container](#windows-inside-a-window-the-mdi-container)
- [Coloured text, and a second text area that was never born](#coloured-text-and-a-second-text-area-that-was-never-born)
- [The toolkit learns five controls, and where new ones go](#the-toolkit-learns-five-controls-and-where-new-ones-go)
- [The window stays alive while downloading, and the mailbox has an owner](#the-window-stays-alive-while-downloading-and-the-mailbox-has-an-owner)
- [The browser runs JavaScript, and there are two engines](#the-browser-runs-javascript-and-there-are-two-engines)
- [Cookies, both halves of them](#cookies-both-halves-of-them)
- [Sound: four cards and MIDI](#sound-four-cards-and-midi)
- [Google is not a target for the browser, and now we know why](#google-is-not-a-target-for-the-browser-and-now-we-know-why)
- [The desktop has a console of its own, shuts down, and speaks your language](#the-desktop-has-a-console-of-its-own-shuts-down-and-speaks-your-language)
- [The browser holds a real page: layout, images, characters, forms](#the-browser-holds-a-real-page-layout-images-characters-forms)
- [Real users: two accounts, `sudo`, and a recovery when login is broken](#real-users-two-accounts-sudo-and-a-recovery-when-login-is-broken)
- [`ls -l`: permissions and owners are visible](#ls--l-permissions-and-owners-are-visible)
- [The screen is recomposed only where it changed](#the-screen-is-recomposed-only-where-it-changed)
- [The browser: tables, lists, `<pre>` and style sheets all the way](#the-browser-tables-lists-pre-and-style-sheets-all-the-way)
- [«About», and the clock that was not disappearing](#about-and-the-clock-that-was-not-disappearing)
- [A browser: from the network to the screen](#a-browser-from-the-network-to-the-screen)
- [Fonts: TrueType, measured against FreeType](#fonts-truetype-measured-against-freetype)
- [`rename` replaces the destination, like POSIX](#rename-replaces-the-destination-like-posix)
- [The taskbar: the clock, and applications that add themselves](#the-taskbar-the-clock-and-applications-that-add-themselves)
- [The graphical interface: a window server in ring 3](#the-graphical-interface-a-window-server-in-ring-3)
- [The desktop: `/exwin`, taskbar and start menu](#the-desktop-exwin-taskbar-and-start-menu)
- [Shared libraries: `exwin.so`, `exdlg.so`, `libc.so`](#shared-libraries-exwinso-exdlgso-libcso)
- [Installing by components](#installing-by-components)
- [Four old defects, and what they have in common](#four-old-defects-and-what-they-have-in-common)
- [Drivers: the machine picks them, they are not copied wholesale](#drivers-the-machine-picks-them-they-are-not-copied-wholesale)
- [A bigger shell: VESA graphics mode and `svga.drv`](#a-bigger-shell-vesa-graphics-mode-and-svgadrv)
- [Two images, and nothing is left out](#two-images-and-nothing-is-left-out)
- [The tools install themselves: `toolinst`](#the-tools-install-themselves-toolinst)
- [Paths and messages: say one thing, and say it true](#paths-and-messages-say-one-thing-and-say-it-true)
- [Networking — from the PCI bus to an FTP client](#networking--from-the-pci-bus-to-an-ftp-client)
- [CPU — SSE, SSE2, SSE3, MMX](#cpu--sse-sse2-sse3-mmx)
- [Filesystems](#filesystems)
- [Shell and commands](#shell-and-commands)
- [libc](#libc)
- [Compilation chain](#compilation-chain)

---

## Type the next command while the first one runs; ssh shows at once what a program prints (kbd.drv 0.018, sshd 0.005, kernel 0.409) — tested in QEMU

- **On the console**, what was typed while a command ran was shown and then lost. Now
  commands typed early run one after the other, and a line left half way is finished
  at the prompt, as on Linux.
- **With `ssh`**, what a program printed stayed inside `sshd` until a key was pressed:
  the prompt itself showed up only after the first Enter. Now it comes by itself, in
  about a tenth of a second.
- A key pressed while `sshd` was sending data could be lost and break the session: now
  it is kept.
- Whoever logs in with `ssh` has two minutes to type the password.

**Tested** in QEMU at 32 and 64 bit: `tools/prova_anticipo.sh` (new) and
`tools/ssh_malformati.py`. Not yet on real machines.

## NVMe disks are seen, installed on and started from; GPT and MBR tables on disks with 4096-byte blocks (kernel 0.409, svga.drv 0.010, voci 201 and 183) — tested in QEMU

- **NVMe disks**: M.2 and PCI Express SSDs, often the only disk of a recent PC, were
  not seen. Now they are `hd0`-`hd3` like the others: `disk`, `fdisk`, `mkfs`,
  `install` and starting from the BIOS. Up to four. With the 32-bit system the BIOS
  has to keep them below 4 GB ("Above 4G Decoding" off).
- When the disk does not answer, the controller is started again and the command
  repeated; at shutdown the disk is told, as the specification asks.
- The interrupt the BIOS declares is tried before it is used: when it is wrong the real
  one is found (a read went from 0.1 to 10 ms, or everything stopped).
- **4096-byte blocks**: read and written, and the MBR and GPT tables are counted in
  those blocks. The BIOS cannot start from such a disk: `install` says so.
- An AHCI or IDE disk whose interrupt never fires is no longer slow: after 32 commands
  it is looked at by the clock again, with a line in `dmesg`.
- `svga.drv` no longer repeats its comment in `kernel.cfg` at every change, and says
  when `/boot/avvio.sh` starts the card at another mode.

Tested in QEMU at 32 and 64 bit: `tools/prova_nvme.sh`. Not yet on a real disk.

## Waits last what they say, files go past 2 GB, real process groups and sessions (kernel 0.409, ext4.mod 0.016, sh 0.023, ls 0.007) — tested in QEMU

- **Waits to the microsecond**: `usleep`, `nanosleep`, `poll`, POSIX timers,
  `alarm` and the rest woke on the clock's tick, every 10 ms: a timer could fire up
  to 10 ms **early**, and `usleep(1000)` took 10 or 20 ms. Now they fire at the
  instant asked for and never before, with the APIC's timer. Without an APIC they
  wait for the tick, but are never early. `timerfine = 0` in `/boot/kernel.cfg`
  goes back to the tick; `/proc/interrupts` counts the fine ones in the line `fine`.
- The clock (`gettimeofday`, `clock_gettime`) no longer moves in steps of 10 ms.
- **Big files**: on ext2, ext3 and ext4 a file goes past 2 and 4 GB, up to the
  disk's limit; writing there used to give EFBIG. `lseek64`, `pread64`, `pwrite64`,
  `ftruncate64`, `fseeko64` and the others are there. On FAT the limit is still 4 GB
  less one byte, that format's own.
- `lseek` knows **SEEK_DATA and SEEK_HOLE**: who copies a file can skip its holes.
- **Process groups and sessions** (`setpgid`, `setsid`, `tcsetpgrp`, `killpg` and the
  rest) are POSIX's: the library used to answer made-up numbers. Ctrl+C stops the
  whole pipeline or the whole script, not one program; closing the terminal sends
  SIGHUP; resizing the window sends SIGWINCH. A process still cannot be suspended:
  Ctrl+Z, SIGSTOP, SIGTTIN and SIGTTOU stop nobody.
- Reading the terminal's side (the master of a pty) with `O_NONBLOCK` waited all the
  same: now it gives EAGAIN.
- On ext2 revision 0 (`mke2fs -r 0`) files created by EX-OS made `e2fsck` complain;
  and a renamed symbolic link was marked as a file in its folder.

**Tested** in QEMU at 32 and 64 bit: `tools/prova_tempo.sh` (one and four processors,
and without an APIC), `tools/prova_sonno.sh` (waits measured with the processor's counter), `tools/prova_filegrandi.sh` (files of 5 GB, with `e2fsck` from
outside), `tools/prova_sessioni.sh`. Not yet on real machines.

## Pipes hold 64 KB, flock follows the open file, writev is one write, ulimit -f is obeyed (kernel 0.409, voce 198) — tested in QEMU

- **Pipes and Unix sockets hold 65536 bytes**, as on Linux: it was 4096. The
  pages are taken only when needed. `poll` says "writable" only when there is
  room for 4096 bytes.
- **`flock` belongs to the open file**, not to the process: two `open` calls of
  one program exclude each other, `dup` and `fork` share the lock, and closing
  another descriptor no longer drops it. A program that relied on the old
  behaviour may find itself waiting for itself.
- **`writev` is one write**: programs appending lines to the same log no longer
  cut each other's in half; on UDP it sends one datagram, not one per piece. New
  `preadv` and `pwritev`.
- **The limit on file size** (`setrlimit`, RLIMIT_FSIZE) is obeyed: SIGXFSZ and
  EFBIG.
- **Reading a mapping past the end of the file** is SIGBUS; it was zeros. Pages
  already read before the file was cut stay readable.
- **`recv` with `MSG_PEEK`** works on Unix sockets, descriptors included.
- **Errors as on Linux**: `open("")`, `file/`, `rmdir("folder/.")` that deleted
  the folder, `getcwd` in a short buffer, `chdir` to a file, a name over 255
  characters, `waitpid`, `mmap` and `msync` with wrong arguments. `int3` is
  SIGTRAP.
- **Whoever waits for a child knows which signal ended it**: it was always SIGINT,
  with `kill -TERM` and `kill -KILL` too.

**Tested** in QEMU at 32 and 64 bit (`tools/prova_chiamate.sh`; the same program
passes on Linux).

## Floating-point numbers are read and written exactly, a complete scanf, malloc no longer brings a program down at 32 bit (kernel 0.409, listabug.txt) — tested in QEMU

- **! Floating-point numbers were not exact**: `strtod`, `atof`, `scanf` and
  `printf` could get the last digits wrong, and a number written and read back
  was not the same. The result is now the exact one, as on Linux, in hexadecimal
  (`%a`) and for `long double` too.
- **! `printf("%.600f")` wrote outside its own space** and could bring the
  program down. The precision has no maximum now.
- **! At 32 bit a `malloc` of 2 GB or more took memory away from the program**
  instead of refusing, and the program crashed. It now answers NULL with
  `ENOMEM`; so do `calloc`, `realloc` and `memalign`.
- **A complete scanf**: `%[...]`, `%lc`, `%ls`, `%hhd`, fields as long as needed,
  numbers read whole from a pipe.
- **A complete printf**: `%hd`, `%hhd`, `%ls`, `%lc`, `%n`, in the wide-character
  functions too.
- `strtol` and its sisters stop at the maximum and give `ERANGE`; `atoi` takes a
  `+` sign, tabs and newlines.
- `fopen` with `"a+"` reads from the start; `nanosleep` and `select` refuse a
  negative time instead of sleeping for ever; `inet_aton` reads `127.1`; new
  `execle` and `ualarm`.

Programs built with the libc inside (static) must be built again; the system's
own come ready with netupdate.

**Tested** in QEMU at 32 and 64 bit (`tools/prova_numeri.sh`: the same program on
Linux and on EX-OS, equal outputs) and with hundreds of thousands of random
numbers compared with glibc.

## Accented letters are letters, TZ chooses the time zone, regular expressions as on Linux, strftime and strptime complete (kernel 0.409, tzdata 2026f) — tested in QEMU

- **! A program saw as letters only the English ones.** `iswalpha`, `iswprint`,
  `towupper` and the others answered up to character 127: "è" was no letter, and
  could not be printed. Now they know the whole of Unicode 18.0, and `wcwidth`
  says -1 for a character that does not exist, as on Linux.
- **TZ counts**: `TZ=America/New_York`, `TZ=EST5EDT,M3.2.0,M11.1.0`. Without TZ
  the system's zone stays (`date -fuso`). The names want the zones' data, the new
  package **tzdata**: `netupdate -install:tzdata`. The form with the rules wants
  nothing.
- **Regular expressions** work on characters and not on bytes. `(a)\1`, `{,2}`,
  `\b`, `\w`, `\s` work. `(a*)+$` no longer gives up: the engine is TRE, musl's,
  and the time grows with the text and not with the combinations.
- **`fnmatch` and `glob`** know `[[:digit:]]` and the other classes, and `?` is a
  whole accented letter.
- **`strftime`** also has %C %g %G %k %l %r %u %U %V %w %W, the widths and `%-d`;
  **`strptime`** reads %F %I %z %s %U %C and works out the day of the week and of
  the year.
- `socket()` with a type that does not exist gives EINVAL, with one EX-OS does not
  have ESOCKTNOSUPPORT.

**Tested** by comparing the same program with Linux, inside EX-OS at 32 and 64 bit
(`tools/prova_testo.sh`), and the code with glibc on every character, on 450 zones
and on thousands of random expressions.

## The machine no longer stops while starting because of a broken process queue; the Start menu shows newly installed programs at once (kernel 0.408, pm 0.041) — tested in QEMU

- **! The machine could stop while starting**, once in some hundred boots. A
  program just read from the disk entered the process queue with interrupts on:
  a clock tick at that moment broke the queue. At 64 bit it showed as a "#GP"
  panic. The fault was in code shared by 32 and 64 bit. With that moment made
  longer on purpose, the old kernel stopped at every boot; the new one always
  starts.
- **The Start menu is read again when you open it**, if its file has changed.
  Before, a program installed with the desktop open appeared only after leaving
  the desktop and logging in again.

**Tested** in QEMU at 32 and 64 bit (`tools/prova_menu_riletto.sh` and the
kernel's tests).

## No program stops the machine any more at 64 bit; a damaged stick no longer blocks the files; netupdate reads lists of any size (kernel 0.407, ext4.mod 0.015, netupdate 0.064, voce 198) — tested in QEMU

- **! At 64 bit any user's program could stop the machine** with a signal handler
  that went back to an impossible address: panic "#GP". A mistake that dirtied
  the stack inside the handler was enough. Now only that program ends, with
  SIGSEGV. It did not happen at 32 bit.
- **! A damaged ext2, ext3 or ext4 directory**, with a size close to 4 GB, was
  read for ever and no other program read files any more. Now it is refused, and
  `dmesg` says which: that volume needs `e2fsck` on Linux.
- **netupdate reads lists of any size.** Over 2 MB it stopped, and that machine
  could not update any more.

**Tested** in QEMU at 32 and 64 bit (`tools/prova_listabug.sh`,
`tools/prova_verifiche.sh` with lists of 5 and 2.5 MB).

## Whoever waits for the disk sleeps, and an interrupt wakes at once: quicker reads and answers on an idle machine (kernel 0.406, voce 194) — tested in QEMU

- **The disk tells when it is done**, with an interrupt (IDE in DMA and AHCI),
  and the program that waits sleeps instead of looking at the registers over and
  over. Measured in QEMU, one processor, a disk of 2 ms per request: while
  waiting the processor is free for about 85% of the time instead of 25%; a read
  costs 2.6 ms on average instead of 2.8.
- **! On an idle machine whoever an interrupt woke could wait up to 10 ms**
  before starting again: disk, network, keyboard. The idle processor went back
  to sleep without looking. Now it starts at once. In QEMU with the ne2k one
  datagram out of three came almost half a second late; with 0.406 all within
  30 ms (one run of 16 each, at 32 and 64 bit).
- `discoirq = 0` in `/boot/kernel.cfg` goes back to the old way, should a machine
  read its disk badly. `cat /proc/interrupts` counts the disk's interrupts.
- If the interrupt does not come, or another card keeps the line busy, the
  kernel goes back to timed looks by itself.

**Tested** in QEMU at 32 and 64 bit (`tools/prova_discoirq.sh`,
`tools/prova_irq_condiviso.sh`) and on a real 64-bit PC (AHCI): a read from
8.1 to 6.4 ms on average, the worst one under load from about 350 to 17-27 ms.

## PIE programs start, the users' supplementary groups, chown and the errors as on Linux (kernel 0.404, voce 189) — tested in QEMU

- **PIE programs** (`gcc -pie`, what gcc makes by itself on every Linux of
  today) start at 32 and 64 bit. The kernel used to refuse them and every port
  had to be built with `-no-pie`. They always start at the same address: random
  addresses (ASLR) are not there yet.
- **Supplementary groups**: `setgroups`, `getgroups` and `initgroups` are real,
  up to 65536 per process. The group's permissions on files, shared memory and
  terminals look at them, children inherit them, `id` lists them and
  `/proc/PID/status` has the `Groups:` line. `setgroups` used to answer yes and
  do nothing.
- **The owner of a file may give it to a group they are in**; `chown` used to be
  root's only.
- **! `chown(file, -1, group)` wrote -1 as the owner** instead of leaving the
  one that was there (`fchown` was right). A file left with an absurd owner is
  repaired by root with `chown`.
- **`file/x` where `file` is not a folder** answers ENOTDIR, and making a file in
  a missing folder ENOENT. The first used to be ENOENT, and creating gave "I/O
  error" with a healthy disk.

**Tested** in QEMU at 32 and 64 bit (`tools/prova_pie.sh`). Not yet on real
machines.

## USB sticks read and write much faster; the screen at 640x480 without VESA too (kernel 0.403, xhci.drv 0.011, ehci.drv 0.008, ohci.drv 0.015, uhci.drv 0.011, svga.drv 0.009, voci 184 and 196) — tested in QEMU

- **The sticks**: a transfer waited 10 ms or more every time, and a read makes
  three of them for 4 KB: about 65 KB a second on every controller. Commands are
  now 64 KB and the wait ends when the data arrives.
- On FAT and FAT32 the whole sectors of a big `write()` leave together: each used
  to be a command of its own.
- **The screen**: when the card lacks the chosen resolution, or with `svga = vga`
  in `/boot/kernel.cfg`, the console goes to 640x480 in 16 colours, 80 columns by
  30 rows, boot logo included. Any VGA will do. The desktop does not start in that
  mode: it wants a VESA mode or the card's driver.
- Two programs writing on the console together no longer mix halfway through a
  character: an interrupted scroll left pieces of old rows behind.

**Tested** in QEMU at 32 and 64 bit: `tools/prova_usbdati.sh` (4 MB read and
written, 200 writes of any length and `fsck` on every controller; reads at 24 MB/s
with EHCI, 21 with xHCI, 10 with OHCI, 0.9 with UHCI), `tools/prova_usb.sh`,
`tools/prova_gpt.sh`, `tools/prova_vga16.sh` (with two processors too). The speeds
are QEMU's: not tried yet on real sticks and cards.

## Code put into data no longer runs; any program could stop the machine with one read() (kernel 0.399-0.402, voci 179 and 193) — tested in QEMU

- **Stack, heap, data and mmap's memory no longer run** (NX, at 64 bit): a
  program under attack that jumps into its own data dies of SIGSEGV instead of
  running what was written there. mmap and mprotect obey PROT_EXEC, the loader
  obeys the segments' rights.
- Programs that make code (Exilla's JavaScript) go on working: they ask for
  executable memory as on Linux. An old program without `PT_GNU_STACK` keeps an
  executable stack.
- **SMEP**: the kernel can no longer be led into running a program's code.
  **UMIP**: a program no longer reads where the kernel keeps its tables (sgdt,
  sidt, sldt, str, smsw give SIGSEGV). At 32 and 64 bit.
- What the CPU has is switched on by itself: `cat /proc/cpuinfo` shows `smep`
  and `umip`, the boot log says «protezioni accese» and «NX acceso». If NX is
  missing on a recent CPU, it is off in the BIOS (Execute Disable, XD, NX).
- At 32 bit there is no NX: it wants different page tables (PAE).
- **! Any program could stop the whole machine** with a read() into a read-only
  page, since kernel 0.313. Fixed in 0.399.
- **! Another way to stop the machine, open to any user**: an argument of a
  chosen length ruined the kernel's memory (panic «heap corrotto»). Fixed in
  0.401.
- **A bad pointer given to a system call returns EFAULT**, as on Linux: the
  program used to be killed.
- **The kernel too keeps code and data apart** (at 64 bit): its code cannot be
  written and its data do not run, modules included. A kernel that writes on
  its own code stops at once instead of going on ruined.
- **SMAP, at 32 and 64 bit** (0.405, on the processors that have it): the
  kernel does not see a program's memory unless it opens it on purpose. Open
  for the system calls not converted yet, shut for the others, for interrupts
  and for the kernel's drivers. `/proc/cpuinfo` says `smap`.
- **O_APPEND**: programs appending to the same log file no longer lose lines.
- access() sees the devices again (`/dev/null`, `/dev/urandom`...): it had lost
  them in 0.397.

**Tested** in QEMU at 32 and 64 bit: `tools/prova_nx.sh` (thirteen tries at
running data and the five instructions, on this CPU and on one without the
protections, which starts all the same), and the tests of fork, threads, shared
memory, uids, seccomp, the desktop. At 64 bit Exilla with JavaScript,
WebAssembly and regular expressions. The UEFI start with `tools/prova_uefi.sh`.
Not yet on real hardware.

## GPT disks are read; install on a USB stick no longer writes to the first disk (kernel 0.400, voce 179) — tested in QEMU

- **Disks and sticks with a GPT**, today's Windows and Linux ones, are seen:
  their partitions are called `hd0p1`, `usb0p1` like the others, they mount and
  can be written to. `automount` mounts the sticks by itself. Before, the disk
  was there and its partitions were not.
- Past 2 TiB as well, where an MBR table does not reach.
- If the table at the start of the disk is damaged, EX-OS uses the copy at the
  end; `disk` says so. If both are damaged it makes nothing up.
- EX-OS reads a GPT and does not write it: `fdisk` refuses it as before, and
  **`install` does not accept a GPT disk** (booting from the BIOS wants an MBR
  table).
- **! `install` on a partition of a USB stick could write the boot code to the
  first disk, hd0**, instead of the stick: the MBR's code and the active
  partition. Now it refuses before writing. If it happened, the repair is in
  `help problemi`.

**Tested** in QEMU at 32 and 64 bit (`tools/prova_gpt.sh`, 15 checks): FAT32 and
ext4 on GPT, a damaged primary table, a 3 TiB disk, a stick. The reader was also
tested on the host with randomly damaged tables. Not yet on real disks.

## 64-bit UEFI boot: the CD starts from BIOS and from UEFI, usb64uefi.img for the sticks; keyboard, mouse, sticks and hubs together on USB 3 (kernel 0.398, xhci.drv 0.010, kbd.drv 0.016, pci.drv 0.003, item 192) — tested in QEMU

A machine with UEFI only, without the BIOS compatibility mode (CSM), starts the
64-bit EX-OS. Nothing changes at 32 bit.

- **`dist/exos64.iso`** is the same CD as before, and starts from both.
- **`dist/usb64uefi.img`** (`make usb64uefi`) is the image for the stick:
  `sudo dd if=dist/usb64uefi.img of=/dev/sdX bs=4M conv=fsync`, where `sdX` is
  the stick, which is erased completely. It carries the CD's system, loaded
  whole into memory: at least 512 MB of RAM, and what is written is gone at
  power off. As from the CD, there is no password.
- **Secure Boot must be off** in the board's settings: the loader is not signed.
- For now it is for starting and trying: **installing on a disk that starts from
  UEFI is not there yet**. An installed disk starts as before, from the BIOS or
  the CSM.
- **xhci.drv** serves every device at once: keyboards, mice, sticks, behind hubs
  too, even chained, plugged and unplugged while running. Before it served one
  only, the first it found. With several controllers, one process each. An
  endpoint the device has stalled starts again. Left out: the USB 3 half of a
  hub; plug a USB 3 stick into the machine, not into the hub.
- Started from UEFI, xhci.drv runs by itself; with a BIOS it is turned on by hand
  as before (`xhci.drv -install`).
- A machine without a PS/2 controller no longer stops at boot.
- A card's registers above 4 GB can be reached: xhci.drv, e1000.drv, rtl8169.drv,
  hdaudio.drv.
- Short lower-case names on FAT sticks show in lower case, as on Linux and
  Windows.
- `/proc/uefi` is there only if the machine was started by UEFI.

**Tested** in QEMU with the OVMF firmware: stick and CD, without PS/2, up to the
desktop and the shutdown; a keyboard behind two hubs, unplugged and plugged
again; the same CD with the BIOS. Not yet on a real machine.

## Two new games: EXLander, the Moon landing, and EXSnake, the crystal snake (voce 191) — tested in QEMU

22 December 2026: the user asked for two games for ExWin (voce 191).

- **EXLander**: the classic Moon Lander with modern graphics. Four pads worth from 1 to 5 times, fuel that runs out, rougher ground and more gravity at every level, the record.
- **EXSnake**: a snake of faceted gems. Six crystals, each with its shape, colour, points and length; the body takes the colour of what it eats; two are rare and melt away; the edges can be opened.
- Start > Giochi, at 32 and 64 bit. F4 shows a demonstration. They pause when another window takes the keyboard. `help exlander`. They have no sound.
- **! By mouse the entries of a submenu did nothing** (ExOffice's File > New, from Calc to Writer and back; also in GIMP, FileZilla, Exilla), by keyboard they did: the window server closed the menu under the submenu before the click arrived. The arrow next to New in the toolbar did not open either: the tooltip came up under the pointer and took the click. Fixed in wserver 0.036 and in Qt's platform plugin, libqexwin.so (voce 190): `netupdate -check -yes` and a reboot.
- Tested: the two games on the host with ASan and UBSan and in QEMU at 64 bit, where the demonstrations land and eat by themselves; ExOffice in QEMU at 64 bit both ways: by keyboard, by mouse from File > New and from the toolbar's arrow.

## vsftpd, the FTP server, and FileZilla; the 32-bit boot that now and then ended in a panic fixed in the loader; chroot, effective and saved uids, sockets sent to another process (kernel 0.397, ip.drv 0.032, voce 189) — tested in QEMU

22 December 2026: the user asked for a port of an FTP server and of FileZilla (voce 189).

- **! THE 32-BIT BOOT THAT NOW AND THEN ENDED IN A PANIC**: since kernel 0.382 (4 December) the loader could copy a piece of the kernel into memory shifted by 128 bytes, if an interrupt came during the copy. Measured in QEMU: 32 boots out of 236 had a damaged kernel in memory, nearly always in code that never runs; now and then a panic, each time somewhere else. With the new loader 0 out of 109. The disk is not damaged. Remedy: `netupdate -check -yes` and a reboot, which brings `/boot/stage2.bin` too.
- **vsftpd 3.0.5**, an FTP and FTPS server: `netupdate -install:vsftpd`, then `vsftpd-svc -install`. EX-OS's users log in with their password, each closed in their own directory; TLS 1.3 is offered. `help vsftpd`.
- **FileZilla 3.72.1** in the Internet group of the Start menu: `netupdate -install:filezilla`. With it wxWidgets 3.2.12, GnuTLS 3.8.14, Nettle 4.0, GMP 6.3.0, libfilezilla 0.59.0 and fzssh 1.5.2, all shared.
- **chroot** (kernel 0.397): a directory becomes the "/" of a process; `access()` really looks at the permissions.
- **Real, effective and saved uids** (kernel 0.397) as POSIX wants: `seteuid`, `setreuid`, `setresuid` and the same for groups. A root service can work as a user and become root again. `getgid` now answers the kernel's group.
- **A TCP or UDP socket can be sent to another process** with `sendmsg` and SCM_RIGHTS (kernel 0.397, ip.drv 0.032).
- **memfd with seals** (kernel 0.396): `F_ADD_SEALS`, `F_GET_SEALS`. In the libc also `crypt`, `getspnam`, `wordexp` and `dup2` on a socket.
- Tested in QEMU at 32 and 64 bit: vsftpd from the host and from EX-OS's ftp client (login, wrong password, listing, upload and download, TLS 1.3, reboot), sockets to another process, uids, chroot, seals; FileZilla 8 checks out of 8 at 32 and 64 bit. Found by the tests: a UDP datagram that arrived while nobody was reading was lost, now ip.drv queues it.

## SIGIO for the programs that ask for it, stat and readdir in Linux's shape, the holes left by munmap reused, MULTIKEY in the Terminale (kernel 0.395, wserver 0.035, libexwin.so 0.001, D67, D57, D64, D54) — tested in QEMU

22 December 2026, the questions of the queue answered by the user (D57, D64, D54) and D67.

- **SIGIO** (D67, kernel 0.394): `fcntl(F_SETOWN)`, `F_SETOWN_EX`, `F_SETSIG` and `F_SETFL` with `O_ASYNC` now work. The kernel sends SIGIO, or the signal chosen with F_SETSIG (with `si_fd` and `si_band`), when a pipe, FIFO, terminal, pty, eventfd, named Unix socket or inotify descriptor becomes ready. alsa-lib's asynchronous handlers and older programs use it.
- **stat, fstatat and getdents64 in Linux's shape** (D57, kernel 0.395): the kernel writes the libc's `struct stat` and Linux's `linux_dirent64` itself, and `statfs` writes Linux's `struct statfs`. `readdir` reads a directory through its descriptor in batches. `fstatat` takes `AT_SYMLINK_NOFOLLOW` and `AT_EMPTY_PATH`. This is what the Firefox sandbox broker needs, and every program benefits. Older kernels still answer, and the libc falls back to the old calls. `stat` now follows a symbolic link as POSIX says; `lstat` describes the link itself.
- **Memory given back** (D64, kernel 0.395): an allocation of 256 KB or more is mapped by itself and returned to the system with `free()`. A hole left by `munmap` in the middle of the space is reused by the next `mmap` that fits, so long-running programs that allocate and free large buffers no longer push the top of their memory higher and higher.
- **MULTIKEY in the ExWin Terminale** (D54, wserver 0.035): FreeBASIC programs see which keys are held down in the Terminale too, not only at the console. The keys come from the window server through the new `/exwin/lib/libexwin.so`, and only to a program under the window that has the keyboard.
- Tested: at 32 and 64 bit in QEMU: tools/prova_sigio.sh, prova_eventfd.sh, prova_getdents.sh, prova_buchi.sh, prova_statfs.sh, prova_stat.sh, prova_swapmem.sh (VmRSS back to 364 kB after free), prova_multikey.sh (2 of 2), prova_freebasic.sh, prova_seccomp.sh (83 checks), prova_codice.sh and prova_desktop.sh, all passed.

## ExPdfViewer reads PDF documents in a window (expdfviewer 0.001, voce 188) — tested in QEMU

21 December 2026: the user asked for a native ExWin program that reads PDF documents by itself (voce 188).

- **ExPdfViewer** is in the Office group of the Start menu, and a double click on a .pdf in the file manager opens it. From a Terminale: `expdfviewer documento.pdf [pagina]`.
- **Reading**: Page Down / Space and Page Up / Backspace move a screen at a time and go on to the next or previous page; Home and End go to the first and last page; the arrows, the wheel and dragging move the page.
- **Size**: W fits the width (the default), P shows the whole page, 1 is 100%, and + and - zoom from 25% to 400%.
- **Ctrl+G** goes to a page, **Ctrl+F** finds a word (Ctrl+F again or F3 goes to the next page that has it), **Ctrl+I** shows the properties (title, author, pages), Ctrl+O opens, Ctrl+Q closes. A document with a password asks for it.
- How it works: the drawing is Poppler's (pdftoppm, pdfinfo, pdftotext) and the window is ExWin's, the same split as vlcapri and VLC. The next page is drawn while you read the current one. The pictures live in /tmp/expdf-PID-* and are deleted when the program closes.
- It is in the `poppler` package, at 32 and 64 bit: `netupdate -install:poppler -yes`. `help expdfviewer` explains it all.
- Tested: tools/expdfviewer/prova-netinst.sh at 64 bit in QEMU, 12 of 12 (netupdate -install:poppler from the test repository, the Start menu line and the .pdf type, the first page and End's last page on screen, Ctrl+Q with code 0, the pages in /tmp removed at exit, no fault).

## GIMP opens HEIC, AVIF, JPEG XL, OpenEXR, FITS, WMF, QOI and PostScript pictures, and writes MNG (Ghostscript 10.08.1, voce 186) — tested in QEMU

21 December 2026: the rest of voce 186, after WebP. Each library is its own package, at 32 and 64 bit, and GIMP wants the ones it uses: `netupdate -check -yes` brings them with GIMP.

- **HEIC and AVIF open** (iPhone photos, AV1 pictures): libheif 1.23.7 with libde265 1.1.3 (HEVC) and dav1d (AV1). They open; saving them needs encoders (x265, aom) not ported yet.
- **JPEG XL opens and saves**: libjxl 0.13.0 on Highway 1.4.0, Brotli and Little CMS 2.
- **OpenEXR opens and saves** (high dynamic range): OpenEXR 3.5.5 with Imath 3.2.3 and libdeflate 1.27.
- **FITS opens and saves** (the astronomers' format): CFITSIO 4.8.0. For it the libc got `<sys/fcntl.h>`, the old name of `<fcntl.h>` that glibc keeps.
- **WMF opens** (Windows Metafile drawings): libwmf 0.2.17, with its 35 standard fonts in `/exos/share/libwmf/fonts`.
- **MNG saves** (PNG's animated cousin; GIMP writes it and never read it): libmng 2.0.3.
- **QOI opens and saves**: qoi.h, a single header built into GIMP's plug-in.
- **PostScript and EPS open** (the user: "si porta ghostscript"): Ghostscript 10.08.1 as a shared library (libgs.so.10) with the `gs` program, its own package `ghostscript` at 32 and 64 bit, on the system's zlib, libpng, libjpeg, libtiff, OpenJPEG, FreeType and Brotli (none of its bundled copies). Its configure did not know EX-OS and linked libgs.so as a program: EX-OS joins Linux's cases. Ghostscript is under the AGPL 3.
- Still missing: XPM (libXpm wants X11's libraries), saving HEIC/AVIF.
- Tested: tools/gimp-exos/prova-netinst.sh in QEMU at 64 bit, 32 of 32 (`netupdate -install:gimp` from the test repository with 69 packages; .jpg .tif .gif .bmp .webp .ico .tga .pcx .ppm .jp2 .png .jxl .exr .fits .qoi .wmf open 40x30 in the right colour, an .eps (tools/prove/eps_campione.py) opens in the right colour, .heic and .avif 64x64, a PNG saves as .mng; GIMP's window, Ctrl+Q with code 0, no fault). The EXR, FITS, WMF and QOI samples are written by the test (tools/prove/), checked first with the libraries' own tools. GIMP is 64-bit only for now; the libraries are at 32 bit too.

## GIMP opens WebP pictures, and its formats are tested one by one (libwebp 1.6.0, voce 186) — tested in QEMU

17 December 2026: the user reported that GIMP did not open JPEG and other formats (voce 186).

- **WebP opens and saves**: libwebp 1.6.0 in its own package, `libwebp` (32 and 64 bit), which GIMP now wants, and GIMP's file-webp plug-in.
- **JPEG, TIFF, GIF, BMP, ICO, TGA, PCX, PPM, JPEG 2000 and PNG open**: GIMP installed from the network package opens each of them and saves it again as PNG. If a JPEG still does not open on your machine, update with `netupdate -check -yes` and say how you opened it (File > Apri, a double click in the file manager, the command line).
- Still missing, because their libraries are not ported yet: HEIF/AVIF, JPEG XL, XPM, MNG, OpenEXR, WMF, FITS, PostScript/EPS.
- Tested: tools/gimp-exos/prova-netinst.sh in QEMU at 64 bit, 23 of 23 (`netupdate -install:gimp` from the test repository with 57 packages, then the same 40x30 picture made on the host as .jpg .tif .gif .bmp .webp .ico .tga .pcx .ppm .jp2 .png, each loaded by GIMP and written back as PNG with the right size and colour; GIMP's window, Ctrl+Q, no fault). tools/gimp-exos/prova.sh at 64 bit, the same formats from the disk. GIMP is 64-bit only for now.

## ExEditor and ExIDE write code: the list of names, line numbers, the colours of seven languages, suggestions while you type (exeditor 0.011, exide 0.033, excodice.so 0.003, exwin.so 0.049, voce 185) — tested in QEMU

17 December 2026: the user asked for ExEditor to become a code editor like the ones in IDEs, with the work in a library that ExIDE shares (voce 185).

- **The language is told by the extension**, when the file is opened and when it is saved: C (.c .h), C++ (.cpp .cc .cxx .hpp .hh), FreeBASIC (.bas .bi), Java (.java), Rust (.rs), PHP (.php) and HTML (.htm .html). A new text saved as prova.c becomes code at that moment; a .txt stays text, as before.
- **Line numbers** to the left of the text.
- **Colours**: keywords, types, functions, variables and fields, constants, strings, numbers, comments, directives and operators. In HTML also tags, attributes and comments, the CSS inside `<style>` and the JavaScript inside `<script>`; in a .php, the HTML outside `<?php ... ?>`.
- **The list of names on the left**: structs or classes (with their fields and methods under them), functions, variables, pointers, constants and types. A click takes the text to the name and selects it. It updates one second after the last key, and closed groups stay closed. In ExEditor it hides from Visualizza > Elenco dei nomi (codice).
- **A box offers names while you type**, from the second letter: the file's names (a function's variables only inside that function), those of the included files (`#include "x.h"` from the file's folder, `<x.h>` from /exos/include), the keywords and the words already written. Up and Down choose, Enter or Tab write, Esc closes, Ctrl+Space opens it whenever you want. After `x.`, `x->` and `x::` it offers the fields and methods of x's type; `this.` and `$this->` those of the class you are in.
- **After a function's `(`** its signature appears above the line, with the parameter you are writing highlighted, until the bracket closes.
- **In HTML, the syntax and a complete example** (the user: "quando in html scrivo sty mi suggerisce style ma non mi fa vedere la sintassi"): for the chosen row the box shows, above the line, the syntax and under it an example, for every tag, attribute and CSS property. In the text "sty" offers `style` and Tab writes `<style></style>`; in a tag Tab writes `style=""` and opens the CSS properties; Tab on a property writes `color: ` and offers its values, with the example `color: #336699;`. It works inside `style="..."` and inside `<style>` (there also selectors and states such as `hover`). The tip wraps by itself when it is wider than the area (exwin.so 0.049).
- **C++ files with `<iostream>` no longer use up the RAM**: every header copied the names of everything it included, once per path, and with the C++ library's web of headers one `#include <iostream>` reached almost 10 GB (on the .253 the console said "RAM finita" and telnetd could not start). Now each header keeps only its own names and the open file visits each one once: 15 MB. The C++ headers in `/exos/include/c++` are really searched, so the box offers `cout`, `std::string`, `vector` too.
- **The same in ExIDE**: in the Sorgente window (the list of names in place of the list of functions) and in the file editor.
- For programmers: it all lives in /exwin/lib/excodice.so (`excodice.h`). exwin.so 0.048 gives text areas a hook that sees every key (`ex_textarea_set_key_hook`), a box and a tip drawn by the area itself (`ex_textarea_set_popup`, `ex_textarea_set_tip`), `ex_textarea_move_cursor` and five new colours for code. In exwin.bi too.
- `help exeditor` explains it all. If ExEditor or ExIDE do not start after a half-done update: `netupdate -check -yes`.
- Tested: tools/prova_codice.sh at 32 and 64 bit in QEMU, every check passed (the list with somma() and punto left of the text, the line numbers, "so" offers somma, after `(` the signature with int a highlighted and after "1, " int b, "origine." offers x and y, a click on conta in the list goes to line 6, ExIDE's file editor with its list and the box). On the host the seven samples of lib/excodice/prova, and under AddressSanitizer libc.c, exwin.c, exide.c, 140 random files and 4000 random keys over 77 files, without a fault. libc.c (25 thousand lines) is indexed in 127 ms on the host. Not yet on the test PC.

## The screen's resolution changes without a reboot (kernel 0.393, wserver 0.034, exwin.so 0.047, pm 0.040, bga.drv 0.003, svga.drv 0.008, hwconfig 0.013, vmsvga.drv 0.003, nv50.drv 0.017, host 0.002, voce 184) — tested in QEMU

16 December 2026: the user asked for the screen's mode to change while the system runs (voce 184). This is the first step: the desktop follows a new mode.

- **Impostazioni > Video changes the resolution now**, on a card whose driver offers it: the list comes from the driver, **Prova...** switches at once and asks within 15 seconds whether to keep it (no answer: the old mode comes back by itself), **Applica** switches and writes the mode for the next boots (asking for root's password, as before). Without such a driver the panel works as before, through a reboot.
- The windows follow: the desktop and the taskbar take the new size, the clock stays in its corner, maximized and full-screen windows fill the new screen, the others are pulled back inside it.
- Drivers that offer it: **bga.drv** (QEMU and VirtualBox VGA; `bga.drv -servizio`, written into /boot/avvio.sh by `bga.drv -install`) and **nv50.drv** on a VGA output (the GeForce of the test PC), whose 2D engine follows the new mode. On nv50 the mode chosen in the panel now reaches /boot/avvio.sh: until now the panel wrote kernel.cfg, which nv50 did not read, so 1280x1024 stayed 1024x768.
- For programmers: `ex_screen_set_mode()` and the `EXM_SCREEN` message in exwin.so; the protocol between the desktop and the card's driver is drivers/accel/video_proto.h.
- **A window being made no longer loses the messages that arrive meanwhile** (exwin.so): the events, a new size or place that came while a program was opening a window were thrown away; a window resized in that moment went on drawing into its old picture.
- **The desktop finds the card's 2D engine when it comes, and draws by itself when it goes** (wserver 0.033): the engine was looked for once, when the desktop started - a driver started later was never used, and one that stopped left every drawing asking a program no longer there. Now it is looked for every two seconds.
- **A card's driver stops without a reboot** (kernel 0.393, wserver 0.034, bga.drv 0.003): `bga.drv -ferma` puts back the mode the machine booted in and stops the driver's service, with the desktop on too - the desktop goes back to that mode first. The kernel keeps the boot mode and takes the screen back when a driver gives it.
- **Cards without a driver of their own change mode without a reboot too, from the Video panel as well** (svga.drv 0.008, kernel 0.393): `svga.drv -servizio` runs the card's video BIOS inside X.Org's x86emu emulator, the same at 32 and at 64 bit, so the modes the BIOS offers (VESA) change at once from Impostazioni > Video, from `svga.drv -modo 1024x768`, and go back with `svga.drv -ferma`. hwconfig 0.013 (and `svga.drv -install`) starts the service at every boot where no card driver is started; it steps aside by itself when one takes the card. The BIOS never runs on the real processor; one that does not return within 5 seconds is stopped and the mode before stays.
- **Names behind an alias always resolve** (voce 180 L 4.2): when a name is an alias (CNAME) and the server does not send the final address in the same answer, both resolvers (the libc's, used by Exilla and the ported programs, and the system's, used by netupdate, ping and host) now ask for the alias, as Linux does. Before, they said the name did not exist. The libc also took the first address in the answer even when it belonged to another name. The system's resolver now asks again over TCP when the answer is too long for UDP.
- **errno and the thread's identity in one read** (voce 180 J, kernel 0.393): every errno and every pthread_self looked through a table of all the program's threads; with a hundred threads (Firefox) that was a hundred comparisons each time. The kernel now leaves room after the thread pointer, and the libc keeps errno, the thread's descriptor and the table of its libraries' thread variables there: one read, 2 ns. On an older kernel the libc still uses the tables.
- **GTK 4 no longer keeps the processor busy** (voce 182, kernel 0.393): an idle GTK 4 window used the whole processor (measured: 10 seconds of processor time in 10 seconds at 32 bit, 3.7 at 64), against nothing for the same window in GTK 3. Two causes, both fixed. The monotonic clock moved in 10 ms steps: it now has the processor's own resolution (the tick plus the TSC, never going back), as on Linux. And the ExWin backend let GTK 4 start its next frame at once after each one: it now waits for the next 1/60 of a second, as a compositor does at the next vblank. The same window now uses no measurable processor time, and draws its blinking cursor about 60 times a second.
- **mlock keeps pages in RAM** (voce 181, kernel 0.393): mlock, munlock, mlockall and munlockall did nothing and answered success, so a program that locked its keys (gpg, ssh-agent, the NSS of Exilla) believed them safe from the swap. Now the pages are brought into RAM at once and the swap never takes them, as on Linux. A user may lock up to 8 MB (`memlock` in kernel.cfg; root and drivers without a limit), and getrlimit(RLIMIT_MEMLOCK) says how much.
- **Disks served by a program move bigger pieces** (voce 181, kernel 0.393, ramdisk.drv 0.004): a disk driver that runs as a program (the USB sticks, the RAM disk, tomorrow the SATA disks) received at most 4 KB per request, copied twice. It can now ask the kernel for an area shared with it: requests as big as the area and one copy. The RAM disk (the CD's /tmp) uses it: writing 16 MB went from 15.5 to 22.3 MB/s at 32 bit and from 18.9 to 26.8 at 64. Drivers that do not ask keep working as before.
- **Names for the home network without a DNS: /boot/hosts** (D63): written as Linux's /etc/hosts (`192.168.0.30  nas nas.casa`), it is read before the DNS by every program: host, ping, netupdate, Exilla and the ported programs. Case does not matter, IPv6 lines are skipped. `help hosts`.
- **free() gives big blocks back to the system** (D64): a program with threads that took and freed a lot of memory (64 MB) kept it all until it ended. A free block of 128 KB or more now gives its pages back at once: the memory shown by Gestione risorse goes down after the free.
- **Faster reads from FAT disks and from disks served by a program** (D65, kernel 0.393): a file on a FAT disk (USB sticks, the boot disk) is read in pieces up to 256 KB where the clusters follow each other, instead of one cluster at a time; and the disks served by a program (USB, the RAM disk, the SATA disks after them) now share the kernel's sector cache and its read-ahead with the IDE disks. Measured on a RAM disk: reads from 6.8 to 31 MB/s at 32 bit, from 6.7 to 44.9 at 64.
- **ALSA for the ported programs** (D58): alsa-lib 1.2.16.1 with an `exos` device of its own that plays through the system's mixer, so a program written for Linux's sound (OpenJDK's Java Sound, the first to need it) plays together with the others, on every card EX-OS drives. `default` converts any format.
- **The kernel watches its own code** (kernel 0.393): twice a boot stopped on an instruction that was not the one compiled, as if something had written over the kernel. The kernel now keeps a fingerprint of its code, checks it all every two seconds and says in dmesg where it changed ("TESTO: il codice del kernel e' cambiato"); after a panic it shows the bytes found at the fault. It repairs nothing: it tells who to look for.
- **A parent no longer dies collecting a child that used all the memory**: a finished program kept its RAM until its parent collected it, and the parent's own page might be in the swap. With no RAM left, the parent (often the shell) was killed. The child's memory is now freed first.
- **GTK 3, GTK 4 and Qt programs follow the screen's change**: when the resolution changes with the desktop running, their monitor takes the new size at once (GDK's size-changed and monitor geometry, Qt's screen geometry), so menus, pop-ups and maximized windows are placed on the new screen.
- **VirtualBox's and VMware's card (vmsvga.drv 0.003) in the Video panel too**: its service now offers the modes, Impostazioni > Video changes them with the desktop running, and `vmsvga.drv -ferma` switches the SVGA off and gives the screen back to the boot mode. The Video panel opens its list on the current mode, with the bigger ones in sight (with the whole VESA list, 1024x768 was below the box's edge).
- **The GeForce's driver stops without a reboot too** (nv50.drv 0.017): `nv50.drv -ferma` gives the screen back to the size the machine booted in, as bga.drv and vmsvga.drv do.
- Still to do in voce 184: trying `nv50.drv -ferma` on the test PC's GeForce; a minimal VGA mode in the kernel.
- Tested: tools/prova_blkarea.sh at 32 and 64 bit (16 MB written and read back on a RAM disk with the area and the old way, every byte right; requests of 128 sectors; the driver ending under the mount), tools/prova_swapmem.sh at 32 and 64 bit (4 MB locked stay in RAM, whole, while another program eats more than the RAM; the users' limit), tools/prova_dns.sh at 32 and 64 bit with a fake DNS on the host (an alias without its address, a truncated answer, another name's address), tools/prova_tcb.sh at 32 and 64 bit (errno 2 ns with 100 live threads, 53-57 ns with the old tables), the dynamic loader's thread variables at 32 and 64 bit. An idle GTK 4 window measured from /proc before and after (0 ms of processor time now at 32 and 64 bit), GTK 4's whole test at 32 and 64 bit, the timer, signal and EINTR tests at 32 and 64 bit with the new clock. tools/prova_modovivo.sh with svga.drv and with bga.drv at 32 and 64 bit, every check passed (svga: the Video panel changes the mode through the card's BIOS). tools/gtk3-exos/prova.sh, tools/gtk4-exos/prova.sh and tools/qt5-exos/prova.sh at 32 and 64 bit, every check passed, with the screen changed under the open window. tools/prova_fermavideo.sh with vmsvga.drv (-vga vmware) and tools/prova_modovivo.sh with vmsvga.drv at 32 and 64 bit, every check passed; tools/prova_motore2d.sh again at 32 and 64. tools/prova_svgavvio.sh at 32 and 64 bit, 5 of 5. tools/prova_fermavideo.sh with svga.drv at 32 and 64 bit on QEMU's standard VGA and at 32 bit on the Cirrus (the same steps through the BIOS). tools/prova_fermavideo.sh at 32 and 64 bit (bga.drv -ferma at the console and under the desktop at 1024x768: back to 800x600, the desktop laid again, the service gone, the kernel says it took the screen back twice). tools/prova_motore2d.sh at 32 and 64 bit (vmsvga in QEMU: its 2D service stopped with kill and started again under the running desktop, the desktop still drawn). tools/prova_modovivo.sh at 32 and 64 bit in QEMU (800x600 to 1024x768 with Prova, back to 800x600, 1024x768 with Applica; the screen's size read from QEMU's picture; each time the taskbar at the bottom, the desktop's colour up to the new edges and the drives' icons at the right edge; from the CD /boot is read-only, so Applica says the mode lasts until power off). Again after the change to exwin.so: tools/prova_desktop.sh, tools/prova_arresto.sh, tools/prova_irc.sh and tools/gtk3-exos/prova.sh at 32 and 64 bit. Not yet on the test PC's GeForce.

## Programs speak Italian, printf with %1$s, fork with busy threads, the environment from several threads, iconv's code pages (kernel 0.391, ld-exos.so, voce 180) — tested in QEMU

15 December 2026: the libc review the user asked for (voce 180), points C to I.

- **Translated programs speak Italian**: `setlocale(LC_ALL, "")` with `LANG=it_IT.UTF-8` answered "not supported", so GTK, GIMP and every program translated with gettext stayed in English. Every locale name with the UTF-8 character set is accepted now, as musl does: the characters are UTF-8, dates and numbers keep the C locale's form (nothing Italian is pretended), and the name given is what `setlocale` answers — which is what gettext needs to pick the translation.
- **`printf("%2$s di %1$s", ...)`**: translations swap the order of the arguments; the numbered conversions (`%1$s`, `*2$`, `.*3$`) printed "%1" and took the arguments out of step.
- **iconv** converts ISO-8859-2 to -16, Windows-1250 to -1258, KOI8-R, KOI8-U, CP850 and CP866 too; the tables come from Unicode's mapping files through `tools/iconv-tabelle.py`.
- **fork in a program with threads**: if another thread was printing at that moment, the child stayed blocked at its first printf. The child no longer waits for threads that do not exist in it; the environment is safe across fork too.
- **The environment from several threads**: `setenv`, `putenv`, `unsetenv` take a lock; a pointer returned by `getenv` stays valid.
- **Detached threads** (kernel 0.390): a program creating many short-lived detached threads got "resource temporarily unavailable" while every thread had already ended — they waited for the kernel's collector (100 ms). Now the program collects its own when it needs the room. A detached thread that ended immediately could also leave its identity on the next thread.
- **`pthread_mutex_timedlock`** waits on the lock instead of checking it every 10 ms.
- **The stack canary** of every program comes from the kernel's entropy (it was built from the clock and the process number, which anyone can read); `%p` writes all 16 digits at 64 bit and honours a width.
- **A kernel panic when a program with threads ended** (kernel 0.391): about one time in twenty at 64 bit, already in 0.389. Two collectors cleaned up the same program — the shell waiting for it and the kernel's own — and one destroyed its memory map while the other was still taking a thread's stack out of it. A memory map now counts who is using it, and the last one to let go destroys it; the same holds for /proc reading another program and for the swap writing one of its pages.
- **`popen` with many files open**: from the 33rd descriptor on, `pclose` answered "no child" and the child stayed a zombie (a table of 32 from when the kernel had 32 descriptors). The list now grows.
- **The quiet boot no longer counts "kernel.cfg not found" as a problem**: the scheduler asked for the configuration before any disk was mounted; the file was read fine a moment later.
- Tested: tools/prova_forkfili.sh and tools/prova_pos.sh at 32 and 64 bit (the same programs pass on Linux); stdio, signals, many threads, timers, the loader and GTK 3 again on the new libc; with the libc before, the first fork's child stayed blocked and 15 checks of the second failed; with kernel 0.391 the fork test sixty times in a row at 64 bit without a panic (it was one run in fifteen), and the swap under pressure at 32 and 64 bit.

## GIMP 3.2.8 installs from the network, every GTK program finds its fonts, fopen with rb+ writes (fontconfig 2.18.4, voci 178-181) — tested in QEMU and on the .253

15 December 2026: the user's "complete GIMP, so it ends up in the repository and can finally be installed".

- **GIMP 3.2.8 at 64 bit** (Grafica menu): `netupdate -install:gimp` brings it with the 56 packages it needs. Script-Fu works, also in batch mode (`gimp-console-3.2 -i -b ...`); the 104 C and Scheme plug-ins register. The Python plug-ins are left out until PyGObject is ported. At 32 bit GIMP waits for Rust (librsvg).
- **Fonts for every program installed from the network**: fontconfig looked for its configuration in `/exwin/lib/fontconfig`, but its package installs it in `/exos/fontconfig`. GIMP, Glade and every GTK program printed "Fontconfig error: Cannot load default config file" and drew with a fallback font. Now the library looks in `/exos/fontconfig`; `FONTCONFIG_PATH` is no longer needed.
- **`fopen("rb+")` writes** (voce 180): fopen and fdopen read only the second letter, so "rb+", "wb+" and "ab+" opened read-only. The whole mode is read now, with `x` (O_EXCL) and `e` (close-on-exec). `freopen` keeps the descriptor number: after `freopen(..., stderr)` child processes write into the file too.
- Queued: the FileZilla port (voce 178), the kernel and libc reviews (voci 179-180), disk drivers out of the kernel (voce 181).
- Tested: tools/gimp-exos/prova-netinst.sh 12 of 12 (a disk installed from the CD, GIMP and its packages from the network, the menu line, a Script-Fu PNG read back from the disk, the window, Ctrl+Q); tools/gimp-exos/prova.sh 7 of 7; tools/prova_stdio.sh 3 of 3 at 32 and 64 bit. On the .253 the whole system updated with netupdate, GIMP installed: "Gimp sembra funzionare".

## ExIDE's projects build at 64 bit, line numbers in its editor, drop-down lists that scroll, chown user:group (exide 0.032, exwin.so 0.046, exirc 0.002, chmod 0.002, voci 174-176) — tested in QEMU

The user's requests of 13 and 14 December 2026, from the codice fiscale program written with ExIDE on the .253.

- **ExIDE's projects compile at 64 bit** (voce 174): `exwin.h` includes `appmenu.h`, which the 64-bit system never received - every project stopped at the first line. netupdate now brings it; the tools ISO stops if a header it copies includes one that is missing.
- **Line and column numbers in ExIDE's editor** (voce 176): a strip of line numbers on the left of the code (exwin.so `ex_textarea_set_line_numbers`, also for your own programs) and "Riga N, Col M" at the bottom right.
- **Drop-down lists (combo) without limits** (voce 175): entries of any length (they were cut at 31 characters), the text ends with "..." inside the control, the open list shows at most 16 rows and scrolls - scroll bar (arrows, a click in the gutter for a page, the thumb dragged), wheel, PgUp/PgDn, the first letters typed ("rom" finds Roma among eight thousand towns); Enter and Esc close it. Over an open list and over a text area's scroll bars the pointer is the arrow, not the text I-beam.
- **exirc 0.002**: the channel list's buttons follow the window when it grows, the list is drawn at once (it opened grey), the text's scroll bar follows new lines.
- **`chown user:group`** (chmod 0.002): `mario:staff`, `mario:` (his own group), `:staff`, names or numbers; it answered "utente sconosciuto", and a bare user set the group to the uid's number.
- The ExIDE guide explains how to copy to the clipboard and how to fill a list at start.
- Tested at 32 and 64 bit: tools/prova_elenco.sh 12 of 12, tools/prova_exide_righe.sh, tools/prova_irc.sh 15 of 15, tools/prova_chown.sh 9 of 9; on the .253 the user's program shows the 7896 towns and exirc shows the other users' lines.

## FreeBASIC programs read the keyboard and draw at the console and in the Terminale, which now speaks xterm (kernel 0.389, kbd.drv 0.015, exwin.so 0.046, voce 173) — tested in QEMU

The user, 14 December 2026: a FreeBASIC program stopped at the link on `fb_ConsoleKeyHit`, `fb_ConsoleInkey` and `fb_ConsoleGetkey` - "possibly by implementing in the kernel and in the console the calls it needs to work natively".

- **FreeBASIC's library is now Linux's own**, and EX-OS answers what it asks: the console gives the raw key codes (`K_MEDIUMRAW`, kbd.drv 0.015) and the keymap (`KDGKBENT`), the cursor position to `ESC[6n`, and the virtual-terminal calls (`VT_GETSTATE`, `VT_ACTIVATE`). `INKEY`, `GETKEY`, `MULTIKEY`, `LOCATE`, `COLOR`, `CLS`, `CSRLIN` and `WIDTH` work at the console as on Linux. `scanf` on a terminal or a pipe reads only the characters it needs, as glibc (it read a whole line, and FreeBASIC waited for ever).
- **The Terminale speaks xterm** (exwin.so 0.046): colours (16, 256, RGB), bold, underline, reverse, the cursor where the program puts it, the scroll region, the second screen of `less` and `vi`, F1-F12, the mouse for the programs that ask for it (Shift + drag still selects). Programs see `TERM=xterm-256color`. Until now it swallowed every escape sequence.
- **A crash says the right signal**: a program killed by an exception was always reported as SIGILL; now SIGSEGV for a protection fault, and the others as Linux. `ioperm` survives `exec`, as on Linux.
- Not yet: `MULTIKEY` inside the Terminale (FreeBASIC asks X11 there - question D54); `GETMOUSE` at the console needs gpm.
- Tested at 32 and 64 bit: tools/prova_freebasic.sh 3 of 3 (10 checks, GETKEY and MULTIKEY from QEMU's keyboard), tools/prova_xterm.sh 2 of 2 (the answers, a mouse click reported in SGR, the red block on the screen photo), tools/prova_porte.sh 28 checks.

## How a child ended, syscall() with Linux's numbers, who is logged in, the 32-bit boot disk on a set of floppies (kernel 0.388, D44, D45, D46, D47) — tested in QEMU

The user's answers of 9 December 2026 to the evening's questions.

- **A child that dies of a signal says so, as on Unix** (kernel 0.388, D44): `waitpid` gives the status as Unix encodes it and the W* macros are Linux's (`WIFSIGNALED`, `WTERMSIG`...); until now nobody "died of a signal" and a crash looked like an exit code. The shell's `$?` after a crash is 139, as bash says (it was -11). Programs built before keep the old status: the libc has both, so Exilla, GLib and ExOffice already installed are unchanged.
- **syscall() understands Linux's numbers** (D45): Java, Rust, GLib and Firefox's sandbox call the kernel by number - futex, getrandom, memfd_create, the files and sockets, 149 calls per architecture. A memfd is now a file as on Linux: read, write (it grows), lseek, pread.
- **Who is logged in** (D47): getutxent and the <utmpx.h> functions build the list from the live system - the console, telnet and ssh sessions, the desktop, the boot time - with no file that a crash could leave wrong. `/proc/PID/stat` tells the terminal (tty1, pts/3...).
- **The 32-bit boot disk** (D46): `dist/floppy.img` is 2.88 MB with the full logo, as the CD and the USB key; for real drives `make floppy-serie` writes a set of 1.44 MB disks (two today): the loader asks for the next one and refuses a disk of another build. `tools/write_floppy.sh` writes them one after the other.
- Tested at 32 and 64 bit: tools/prova_attendi.sh 3 of 3 (`$?` 139 after a SIGSEGV), tools/prova_syscall.sh 23 checks, tools/prova_utmp.sh (the session on tty1); tools/prova_floppy_serie.sh at 32 (a wrong disk refused, the right one read, the shell).

## exirc, the IRC client; the 32-bit CD boots with the logo; named pipes, extended attributes, the umask, POSIX timers (exirc 0.001, wserver 0.031, exwin.so 0.045, pm 0.039, kernel 0.388, voci 166 and 164, D29) — tested in QEMU

The user, 7 December 2026: "I need an IRC client for existing channels in the style of mIRC, but for ExWin, complete with all the features to work comfortably with the various options".

- **exirc** (Avvio > Internet): servers, channels and private conversations in a tree on the left; the text with mIRC's colours, bold, underline and italics in the middle; the nick list with @ and + on the right, with its right-button menu (whois, op, voice, kick, ban, ignore, CTCP, DCC). TLS with the system's certificates (an unknown certificate shows its fingerprint and asks), SASL, NickServ, several servers at once, reconnection, channels joined again. IRCv3 basics (server-time, multi-prefix, away-notify, account-notify). Aliases, ignore, notify, a log per channel, the channel list with a filter, the channel modes with the ban list, DCC SEND, GET and CHAT. `irc://` and `ircs://` addresses open in it. `help exirc`.
- **A window can ask for attention**: its taskbar entry blinks until it gets the keyboard - exirc does it when someone names you or writes to you privately (wserver 0.031, exwin.so 0.045 `ex_window_attention`, pm 0.039).
- **GTK windows maximize through the desktop** (wserver 0.031, voce 168): the double click on a GTK headerbar and its maximize button now go to the server, which keeps the place to go back to and leaves the taskbar visible; GTK 4's minimize button works.
- **The 32-bit CD boots a 2.88 MB image** with the full logo, as the 64-bit CD already did; the 1.44 floppy is full and boots with the progress bar alone.
- **Towards Java** (kernel 0.388): named pipes (`mkfifo`), extended attributes on ext2, ext3 and ext4 (in the format Linux reads), the umask (until now every file came out 0644 and every folder 0755, whatever the program asked), `fchmod`/`fchown` on an open file, POSIX timers and `sigqueue`, what a signal carries (`siginfo`: who sent it), `mincore`, `/proc/PID/maps`, `dl_iterate_phdr`, `dlinfo`, `statx`. A blocking write to a pipe now writes everything, and up to 4 KB never mixes with another writer's.
- **Why the first sound in Exilla stays silent** (voce 82, studied): its audio decoder lives in a process Firefox starts at the first sound, and that start takes seconds on EX-OS (6-9 s on one processor, 2.4 s on two); the sound comes after. `LD_DEBUG=statistics` now tells, for each library, how long it took to map, relocate and start.
- **Exilla 64 starts again**: the libc now reads and writes IPv6 addresses (`inet_pton`); it knows the programs of the Start menu by name.
- Tested at 32 and 64 bit: tools/prova_irc.sh 13 of 13 (TLS with the certificate asked, SASL, the channel, a DCC file to the last byte, the alias, the blinking taskbar entry stopped by a click, the log, /exit), GTK 3 13 and 14 of 14, GTK 4 14 of 14 (maximized by the server to the work area and back where it was), Glade 6 of 6.

## The shutdown asks first, GTK windows as ExWin windows, GTK's icon themes, one environment file for every user (shutdown 0.002, login 0.010, accesso 0.005, netupdate 0.063, voci 168-172) — tested in QEMU

The user, 7 December 2026, shutting the test PC down with Glade open: "a confirmation is needed, and at least 3 seconds of waiting with a cancel key"; and: "can't the environment variable go into the configuration file of ex_os that every user loads at login?".

- **Spegni, Riavvia and Esci ask first** (pm): a 3 second countdown with "Spegni ora" and Annulla (Enter, Esc); with programs open the window lists them and asks "Chiudi i programmi e spegni" (each asks itself whether to save), and does not go by itself. At the console `shutdown`, `reboot`, `halt` and `poweroff` wait 3 seconds (Esc, n or Ctrl+C cancel); `-f` and scripts do not ask.
- **GTK windows as ExWin windows**: one title bar, as on X11 - the window is born with its frame and loses it when GTK draws its own; dragging and resizing from GTK's bar is done by the server (wserver 0.030); the window stays in the taskbar. Glade no longer freezes when a GtkWindow is created (on the test PC: "restarted and it works").
- **The icon themes** (new packages Tema di icone hicolor and Tema di icone Adwaita 51.0, wanted by GTK 3 and GTK 4): no more "Could not find the icon ... The 'hicolor' theme was not found either". At 64 bit librsvg brings gdk-pixbuf's SVG loader, for GTK 3's -symbolic icons; GTK 4 draws SVG itself, at 32 bit too.
- **One environment file for everybody**: `/boot/ambiente.cfg` (root writes it), then `~/.ambiente` (it wins), read at every login - console, telnet, ssh and the desktop with everything started from the Start menu. `NAME=value` lines, `$NAME` and `${NAME}` expanded, no command ever run. `help ambiente`.
- **Names with # and % in the updates** (netupdate 0.063): MyPaint brushes such as "8B_Pencil#1.myb" arrived wrong or with error 400; the addresses are now percent-encoded.
- **The desktop sees every mounted drive** (libc): the kernel answers at most 4 mounts at a time and the desktop took a shorter answer for the end of the list: a fifth mount (say `/disk` after `/`, `/rdboot`, `/proc`, `/tmp`) never showed. The times measured: a click lights the icon and a double click opens the editor or the file manager within 0.4 seconds, at 32 and 64 bit (tools/prova_scrivania_tempi.sh).
- **Memory goes back to the system and processor time is measured for real** (kernel 0.388, first step towards Java): madvise(MADV_DONTNEED) frees the pages, as on Linux, so a program that releases memory gives it back to the system. The processor clocks of clock_gettime now count the time a program actually computed; before, they returned the time elapsed. A file mapped privately for writing is shared with the cache until the program writes to it. New: /proc/loadavg, sysinfo, getloadavg and other functions the JVM uses. mincore tells which pages of a range are in RAM, and a program's processor time keeps the time of its threads that have already ended. /proc/PID/maps lists a program's memory as on Linux, and dl_iterate_phdr lists the libraries a program has loaded. Named pipes (mkfifo) work as on Linux, and writing to a pipe now waits until everything is written: before, a write into a full pipe returned only part of the data. Files on ext2, ext3 and ext4 keep extended attributes (setxattr, getxattr, the user.* names programs use) in the same format Linux reads, and statx and copy_file_range are there for Java. New files and folders get the permissions the program asks for, less the umask, as on Linux: before, every file came out readable by everyone, even one a program created as private. fchmod and fchown work on open files, and dlinfo tells a program about the libraries it has loaded. POSIX timers are there (timer_create and the rest, on the wall clocks and on a program's or a thread's processor time), and so is sigqueue; a signal now tells its handler who sent it and with what value. A program that starts another one with exec no longer passes its signal handlers on to it, and a blocked SIGCHLD now waits to be collected instead of being lost. inet_pton and inet_ntop read and write IPv6 addresses too (the 64-bit Exilla stopped at start without them).
- **Programs that share a file mapped for writing see each other** (kernel 0.388): with MAP_SHARED both now work on the same pages of the file, as on Linux. Before, each had its own copy, so two programs on the same SQLite database in WAL mode did not see each other's writes. read() and write() see the mapped pages too. The changes reach the disk at msync, at the end of the program and every 30 seconds.
- **Several programs play at once** (ac97 0.006, hdaudio 0.009, sb 0.005, es1371 0.005): the audio driver mixes them. Exilla no longer goes mute while the desktop or explayer plays. Each program plays in its own format and the driver converts it: an 8-bit WAV on an AC'97 now plays at the right speed. With kernel 0.388 the Sound Blaster works again: its buffer used to land above 16 MB.
- **Netlink in the libc** (ip.drv 0.031): `socket(AF_NETLINK, ..., NETLINK_ROUTE)` works as on Linux. It lists cards, addresses, routes and ARP neighbours, and reports when an address or a route changes, waking `poll()` at once. Firefox needs it (Exilla and Exbird learn when the network changes), and so does GLib's network monitor. `getifaddrs` sees every card (eth0, eth1...). Tried in QEMU with tools/prova_netlink.sh.
- **Several network cards at once** (ip.drv 0.031, dhcp 0.005, ipcfg 0.009, netdetect 0.003, the card drivers): every driver drives all the cards of its model (rete0, rete1... in bus order), `netdetect -c` starts every model found, the stack uses each card with its own address (what goes out leaves by the card of the right network, the rest by the default gateway), `dhcp` asks an address on every card, `ipcfg` lists them and `ipcfg -s rete1 -a ...` sets one. Tried in QEMU with three cards on three networks.
- Tested at 32 and 64 bit: tools/prova_arresto.sh 10 of 10, tools/prova_ambiente.sh 12 of 12 (including a `~/.ambiente` pointing to a root file: not read), GTK 3 13 of 13 and GTK 4 13 of 13 with a PNG and an SVG icon of Adwaita.

## The telnet client for Unix and for the BBSes: TLS, CP437 and ANSI, the answer to ESC[6n, ZMODEM, XMODEM and YMODEM, address book and cache; the console draws the double frames (telnet 0.002, kbd.drv 0.014, kernel 0.387, voce 167) — tested in QEMU

The user, 7 December 2026: "the telnet client is so simple it is almost useless: implement the functions, cache, SSL connections, support for old BBSes, and every fix it needs to be stable and efficient".

- **Wherever there is a terminal.** telnet 0.002 uses termios, poll() and the libc's sockets: it works on the console, in the ExWin terminal, inside a telnet or ssh session, and with a pipe (`telnet host 25 < lines.txt`). Before, it spoke to kbd.drv and ip.drv by hand: console only, and a message round trip per key.
- **The whole protocol.** Options by RFC 1143 (a request refused and asked again went unanswered), 255 doubled on the way out (it went bare and the server took it as a command), terminal types in turn (LINUX, ANSI, VT100; with -bbs ANSI, ANSI-BBS, VT100 - it said "EXOS", which no server knows), NAWS with the real size and at every change, BINARY, TIMING-MARK, TSPEED, NEW-ENVIRON (-l). Line mode when the server does not echo (mail, MUDs); Enter is CR NUL to a telnet server, CR LF to the rest; a NOP after 4 minutes of silence keeps the line alive.
- **Ctrl+] opens the menu**: chiudi, stato, manda ayt/brk/ip/ao/ec/el/eof/susp/abort/nop, log, baud, bbs, cs, binario, eco, bs, invio. kbd.drv 0.014: in byte mode Ctrl+] [ \ 6 - Space give the control codes by the key's place, as the Linux console (Ctrl+] typed "]"; on an Italian keyboard it is the "+" key).
- **The BBSes** (-bbs): CP437 and ANSI.SYS's rules (ESC[2J goes home, ^L clears, the glyphs under 32), Backspace ^H; the client follows the cursor and answers ESC[6n - BBSes measure the screen with ESC[255;255H ESC[6n to tell an ANSI terminal - and ESC[c. The server's code page is recognised at the first byte above 127 (CP437 or UTF-8, -cs forces it); DEC graphics (ESC(0) with the CP437 frames; -baud N for animations at a modem's pace, -log FILE to capture.
- **ZMODEM downloads** (the user: "implement ZMODEM too, to download from the BBSes"): when the BBS sends a file the client notices by itself and downloads it into ~/scaricati (-scarica FOLDER), with a progress line; CRC-16 and CRC-32, subpackets up to 8 KB, control characters escaped when the server has no BINARY. Ctrl+X stops it and the piece stays as NAME.parziale, resumed from where it stopped the next time; an identical file is skipped, a different one becomes NAME.1; only the last part of the name, no hidden files, never a command run.
- **ZMODEM uploads** (the user: "implement ZMODEM sending to the BBS too"): when the BBS starts receiving the client asks which files to send ("..." for names with spaces), or takes them from -invia; the menu's "invia FILE..." sends "rz" and starts by itself, as sz does to a Unix host. CRC-32 headers when the other side can, 1 KB subpackets streamed with an acknowledgement every 4 KB and at most 32 KB in flight; what goes out is escaped for telnet (0xFF never becomes an IAC, and without BINARY the CR, which NVT turns into something else); rz -r's resume works (the BBS says where from). After an error it behaves as sz: a ZCRCW when the BBS asks for the same place twice, smaller blocks if it insists, and the ZRPOS that rz repeats for every piece it skips no longer restart the frame ten times. Found that way, against the real rz with broken bytes: an upload died at the first error (too much in flight: rz counts an error per 1.4 KB of garbage and gives up at 20), a repeated ZEOF kept both sides still for a minute, and an ignored ZRINIT crashed lrzsz's rz with a "double free".
- **XMODEM and YMODEM**, for the BBSes that do not know ZMODEM and their old file areas: from the menu `xscarica NAME` (XMODEM with CRC-16, the checksum if the BBS is still silent after three 'C's, 128 and 1 KB blocks), `yscarica` (YMODEM: name, size and date in block 0, the padding cut at the size), `yscarica g` (YMODEM-G: no acknowledgements, as fast as ZMODEM on the Internet; it stops at a broken block), `xinvia [1k] FILE` and `yinvia FILE...`. Without BINARY a CR goes out as CR NUL, as NVT wants; a block that arrives broken is let finish (half a second of silence) and asked again, a broken SOH no longer costs ten seconds. Tried outside EX-OS against lrzsz's sx, sb, rx and rb, also with a byte broken every 3 and 7 KB: all right.
- **TLS** (-tls, port 992) with netupdate's client: system and personal CAs; a self-made certificate shows its SHA-256 fingerprint and asks (the browser's fidati.txt) or is taken with -impronta; the second time the session is resumed (~/.app/telnet/sessioni.dat).
- **Address book and cache**: /exos/telnet/rubrica.txt and ~/.app/telnet/rubrica.txt ("name host [port] [options]"), `telnet -elenco`; when DNS does not answer, the last address is tried, and said.
- **The console** (kernel 0.387): SGR 5 as ANSI.SYS (blink in text mode, the "iCE" bright background on the framebuffer) and 100-107; on the framebuffer it draws CP437 as text mode does - the font had Latin-15 letters where the double frames, half blocks and Greek go (a ╔══╗ frame came out "ÖÜÜI"): the 75 missing glyphs in font8x16_cp437.h, for the console only (exwin.so draws È, À, Ò with those slots).
- Tested at 32 and 64 bit: tools/prova_telnet_client.sh against tools/telnet_bbs_prova.py (a CP437 BBS, a UTF-8 Unix server, a port without telnet, self-made TLS), 63 of 63 (the pipe, TLS refused with the fingerprint then accepted and resumed, the address book, TTYPE, NAWS, ESC[6n, ESC[c, the CP437 art, CR NUL, Ctrl+] with manda ayt, stato and chiudi, the bright ground read on the screen's photo; ZMODEM from lrzsz's real sz: three files with BINARY, the same without BINARY with CR NUL and a .parziale resumed, a slow one stopped with Ctrl+X, every file read back from the disk image and compared; to the real rz: three files asked on the screen with BINARY, a name with a space among them, two from -invia without BINARY plus a missing file skipped, one from the menu's "invia" to a shell that starts rz; from the menu XMODEM-1K down from sx with BINARY, YMODEM down from sb without BINARY, YMODEM-G down, XMODEM-1K up to rx, YMODEM up to rb without BINARY with nasty.bin's CRs as CR NUL). Outside EX-OS the same code against sz with a byte broken every 1.5-7 KB: the files always arrive right; uploads to rz too, with BINARY, and without BINARY up to a byte broken every 3 KB. Also tried against a real Synchronet 3.21: it recognises "ANSI" and the screen size.

## What's new

Entries are marked **tested** when the work has been verified running inside
EX-OS, **to be tested** when the code is there but the proof that counts —
the one on real hardware or on the real case — has not been done yet.

### Gestione risorse, the task manager: processes, graphs of CPU, memory, disk, network and GPU, users; the clock's right button (risorse 0.001, kernel 0.385, ip.drv 0.030, wserver 0.029, exwin.so 0.044, orologio 0.004, voce 143) — tested in QEMU

The user's choices of 3 December 2026 (voce 143): a resource manager like Windows', in Avvio > Strumenti, with the GPU measured by the drivers, drivers and services stopped by root only, and "Chiudi starts the program's own closing, Termina kills it unconditionally"; the right button on the taskbar clock for its settings and for Gestione risorse.

- **Processi**: name, pid, user, CPU, memory, priority and threads of every process, refreshed in place (the choice and the scrolling stay). A click on a heading sorts, a second one reverses. Right button: Priorita' alta, normale, bassa, minima; **Chiudi** sends the X button to every window of the process (wserver 0.029, WIN_MSG_CHIUDI), so the program can ask to save - a process without windows gets TERM; **Termina** is KILL. The kernel decides who may: a user stops only their own processes, root every one; the status line says "serve root".
- **Prestazioni**: the last 60 samples of CPU, RAM, virtual memory (the swap area), disk (busy share and bytes per second), network (the bytes through the card) and GPU (how much the 2D engine works).
- **Utenti**: every user with processes, how many, their CPU and memory.
- **The numbers, from the system**: kernel 0.385 writes the memory of a process in /proc/PID/stat and status (VmRSS, VmSwap), counted on its page tables - it was 0; ip.drv 0.030 counts the bytes of the card (ipcfg shows them; older clients take the shorter answer); sis, nv40, nv50 and vmsvga time their 2D engine.
- **The clock's right button** (orologio 0.004): Data e ora... - date and time, time zone with European summer time, the time server, the time from the network at every boot, a panel over /bin/date (date 0.006: -server:NAME keeps the server in /boot/fuso.cfg) - and Gestione risorse on its graphs.
- **Found by the test**: without /boot/utenti, getpwuid() gave the caller's name for every uid; now the caller, root for uid 0, and nothing for the others.
- Tested at 32 and 64 bit: tools/prova_risorse.sh, 15 of 15 - from the Start menu, sorting, memory in /proc, Priorita' bassa read back from /proc, Termina, Chiudi on Prova font (gone from ps), the six graphs, Utenti, the clock's panel and its Gestione risorse, the refresh saved, no fault.

### The text cursor in ExOffice and in the login window, File > New opens the other application, Calc writes past its hint (wserver 0.028, exwin.so 0.043, kernel 0.384) — tested in QEMU

The user, on 5 December 2026: no text cursor in Writer or Calc, neither steady nor blinking; in Calc "=somma" stopped at "=s" with the suggestions shown; File > New with another kind of document did not open the other application; and in the login window "it types but shows no cursor", until the first letter.

- **The focus, told to the window.** The desktop never told a program when one of its windows got or lost the keyboard: for Qt no window was active, LibreOffice never had a window with the focus and never drew its cursor. wserver 0.028 sends WIN_EV_FUOCO to a window that asks for it (WIN_MSG_FUOCO), at once when it asks and at every change; the Qt plugin passes it to Qt as the active window.
- **A hint does not take the keys.** Calc's suggestion under "=s" is a window of its own: when it appeared it took the focus and the keys went nowhere. A window with WIN_ST_NO_FUOCO (Qt's popups and tooltips, windows that do not accept the focus) goes on top without taking the focus.
- **File > New** opens Calc, Impress and the others from Writer.
- **The caret of every ExWin text box** (exwin.so 0.043): 2 pixels wide and away from the focus ring — it was 1 pixel glued to it, and in an empty box the two were one line — and blinking every half second, only in the window that has the keyboard. The blink redraws the box alone.
- **ExOffice starts again after a power-off.** LibreOffice leaves its socket in /tmp and, at the next start, removes it only if the file says socket: EX-OS wrote a plain file and soffice ended at once. Kernel 0.384 with ext4.mod 0.013 writes a socket's name with its type (mknod for sockets and FIFOs on ext2/ext4 disks); netupdate's check removes the plain file left by an older kernel.
- Tested at 32 and 64 bit: tools/libreoffice-exos/prova-cursore.sh — before, none of the three; after, the cursor blinks (12 photos 0.13 s apart), File > New > Spreadsheet opens Calc, "=somma(" goes in whole; tools/prova_cursore_accesso.sh — the caret blinks in the empty name box, after "mario", and after Tab in the password box only.

### Comments at the end of a line in the shell (sh 0.021) — tested in QEMU

- **Before**: only a whole line starting with `#` was a comment. `grep x file  # why` handed `#`
  and `why` to grep as file names (netupdate's own check of exwin.so fell into it).
- **Now**: as POSIX says, a `#` at the start of a word, outside quotes, comments to the end of the
  line - typed at the prompt, in a script, in `sh -c` and in autoexec.sh. `$#`, `${#v}`, `a#b`,
  `"#"`, `'#'` and `\#` are not at a word start and stay as they are. `help sh` explains it, and
  netupdate's check says when the shell is older.
- **Tested in QEMU**: tools/prova_commenti_sh.sh at 32 and 64 bit, 6 of 6 - typed lines, quotes
  and `\#`, a script line, `ls /boot # elenco`.

### ExOffice, LibreOffice for EX-OS, in the Office group of the Start menu: Writer opens in a window on the desktop (netupdate 0.062, ld-exos.so, kernel 0.383, voce 144) — tested in QEMU

- **Before**: LibreOffice converted documents inside EX-OS with no window, and only at 64 bit; there was
  no package, no menu entry, and the libraries it links (ICU, NSS, Python, fontconfig...) were on no
  machine. Opened in a window it stopped at once: its Qt plugin knew no "exwin" platform and called
  abort(), which in EX-OS ended the program in silence.
- **Now**: `netupdate -install:exoffice` installs **ExOffice** (LibreOffice 26.8 for EX-OS, about
  504 MB at 32 bit, 519 MB at 64, plus Qt, ICU, NSS, Python and the other libraries it wants) and
  the **Ufficio** group of the Start menu: ExOffice, Writer, Calc, Impress, Draw, Base and Math, with their own crystal icons;
  office documents (.odt, .docx, .xlsx...) open with it. The launcher prepares the profile on the
  first start (`~/.exoffice/profilo`, messages in `~/.exoffice/exoffice.log`). The name and pictures
  are ours: "LibreOffice" is The Document Foundation's trademark. `netupdate -remove:exoffice`
  takes it away with its menu entries. The interface is in Italian (menus, dialogs, the
  welcome window); `EXOFFICE_LINGUA=en_US.UTF-8` gives another language.
- **Also**: the library loader follows DT_RPATH up the chain of who loaded a library, as Linux
  does, and when a name is found nowhere it looks where a library higher up that lists it would
  find it - the one Linux has already loaded, since it maps the siblings first (ExOffice found
  `libxml2.so.16` only that way, through DT_RPATH at 64 bit and DT_RUNPATH at 32); abort() says who called it; under `traccia`
  the kernel (0.383) also writes the signals a program catches itself; window titles reach the
  server in its own code page; netupdate (0.062) writes several menu lines for one package.
- **Tested in QEMU**: tools/libreoffice-exos/prova-pacchetto.sh at 32 and 64 bit, 6 of 6 — a disk
  installed from the CD, `netupdate -install:exoffice` from a local server, the packages in the
  register, seven Ufficio entries, .odt to ExOffice, Writer from the launcher fills the screen,
  Esc closes the welcome, typed text appears in the document, `-remove` clears the menu.

### Rust in the 64-bit updates: rustc and its std installed by netupdate compile inside EX-OS (rustc 1.101, voce 159) — tested in QEMU

- **Before**: rustc for EX-OS existed only on the tools CD; netupdate had no Rust to install.
- **Now**: the 64-bit update server has the **rust** application: `rustc` (1.101, LLVM 23 inside)
  and the std for x86_64-unknown-exos, 53 files. `rustc -O prog.rs -o prog` compiles and links with
  the gcc of the tools; threads, panics, processes and procedural macros work. Rust at 32 bit
  is queued (voce 159).
- **Tested in QEMU**: tools/rust-exos/rustc-nativo/prova-nativo.sh — inside EX-OS `rustc -vV`
  answers, a program is compiled and runs, a procedural macro is built as a .so and used, a
  macro that panics ends in "proc macro panicked" and not in a crash. make tools64 and
  make ARCH=x86_64 netinst64 put the [rust] application in the list.

### LibreOffice converts its first document inside EX-OS; a library is loaded once whatever the path that names it (ld-exos.so, kernel 0.382, voce 144) — tested in QEMU

- **Before**: `soffice --headless --convert-to pdf` started, read the file, recognised it as text and
  gave up with "source file could not be loaded". The loader of shared libraries (ld-exos.so)
  told a library already loaded from a new one by the text of its path: LibreOffice reaches
  its own libraries both as `program/libsfxlo.so` and as `program/../program/libsfxlo.so`, so six
  of them (libsfxlo, libcomphelper, libtklo, libfwklo, liblnglo, libsblo) were loaded twice,
  each copy with its own variables — Writer put its document in one, the window loader looked
  in the other. An exec also left the process with the old program's name (ps, /proc/self/exe).
- **Now**: a library is recognised by its file (device and inode, as glibc does): one file,
  one copy in memory, whatever path names it. exec gives the process the new program's name.
  Inside EX-OS, at 64 bit, LibreOffice converts a text file to a PDF with the font embedded,
  exit code 0. LibreOffice is not a package yet: the menu entries and the 32-bit build come next.
- **Tested in QEMU**: tools/libreoffice-exos/prova.sh 64 — `--version` answers, the conversion
  is done twice (the second under `traccia`), the PDF is read back from the disk image (one
  page, the text right, Liberation Mono embedded); tools/prova-dl/prova-dl.sh at 32 and 64 bit
  with a new check: the same library by a path with `..` gives the same handle.

### Symbolic and hard links on ext2 and ext4 disks, ln, and a syscall trace (kernel 0.382, ext4.mod 0.012, voce 144) — tested in QEMU

- **Before**: a symbolic link on a disk could not be opened ("operation not permitted"):
  fontconfig's conf.d, made of links, read none of its rules, the `libfoo.so -> libfoo.so.1`
  names of the ported libraries had to be copies, and an archive with links lost them. There
  was no `ln`, `lstat` was `stat`, and `readlink` knew only /proc. A program that stopped without
  saying why left no trace of the system calls it made.
- **Now**: the kernel reads links made by Linux or by EX-OS, fast (target inside the inode) and
  slow (target in a block), and follows them in every path, across disks, up to 40 (then
  "too many links"). `rm`, `mv` and `rmdir` act on the link itself; `O_NOFOLLOW`, `lstat`,
  `readlink`, `symlink`, `link`, `realpath` and the link type in `readdir` work as on Linux.
  ext4.mod 0.012 writes symbolic links and hard links (`ln -s target name`, `ln file name2`);
  FAT and the CD have none. `ls -l` shows `name -> target`. `tar` and Archivi save and restore
  links, the symbolic ones last, so an archive cannot write outside the folder through one of
  them. `rm -r` (0.002) and the desktop's Delete no longer go INTO a link to a folder and empty
  the real one. `traccia command` writes on the serial line the system calls that failed
  (`-t`: all of them), for the command and its children.
- **Tested in QEMU**: tools/prova_collegamenti.sh 30 of 30 at 32 and 64 bit — links made by
  Linux (fast, slow, to a folder, dangling, a loop, relative with `..`, to another disk), the
  ones made in EX-OS, hard links, `rm -r` over a link, `tar` out and in, then e2fsck on the host:
  the disk is clean. tools/prova_logo.sh (CD, installed disk, graphical login) at 32 and 64 bit.

### Unix sockets with a name, a kernel past 512 KB, the install image at 2.88 MB (kernel 0.382, voce 144) — tested in QEMU

- **Before**: `socket(AF_UNIX, ...)` answered "not supported": only the pairs of
  `socketpair` existed. LibreOffice, which finds its other running copy through a named
  socket in /tmp, stopped there; Qt's local server and MariaDB's socket had nothing either.
  Stage 2 read the kernel below the 640 KB line, so a kernel could not pass 512 KB, and the
  64-bit one had reached 530 KB. The install floppy (`make installa`) and the 32-bit USB key
  copied a `/lib/libc.so` that no longer exists: since 19 November no program started from
  them ("interprete '/lib/ld-exos.so' non trovato").
- **Now**: named unix sockets: `socket`, `bind`, `listen`, `accept`, `accept4`, `connect`,
  `getsockname`, `getpeername`, `shutdown`, `poll`, Linux's abstract names; each connection
  is a pair as in `socketpair`, so fork, dup, exec and `SCM_RIGHTS` work on it as before.
  Stage 2 copies the kernel above 1 MB piece by piece as it reads it: up to 9 MB. The install
  image is 2.88 MB (the kernel alone is 504 KB: 1.44 MB were not enough even compressed), the
  same layout as the USB key, with `/lib/ld-exos.so` and `/dev/ext4.mod`, so `install` can write
  the new disk. `/dev/zero`, `/dev/random` and `/dev/urandom` exist (LibreOffice stopped at
  "cannot read random device"). automount 0.006 no longer tries to mount in /USB the /tmp in RAM
  of the live CD (five red lines at every boot).
- **Tested in QEMU**: tools/prova_unixnome.sh 21 of 21 at 32 and 64 bit and tools/prova_devcaso.sh 11 of 11 (bind, a second bind
  refused, accept with and without waiting, poll, shutdown on both sides, the refused and the
  missing name, the abstract name, what LibreOffice's pipe does); boot from the CD, from an
  installed disk, from the floppy, from the USB key at 32 and 64 bit and from the install
  image, with the new Stage 2. Still to do: the test PC.

### VirtualBox's VMSVGA and VMware's SVGA II with their 2D engine: vmsvga.drv (wserver 0.027, voce 155) — tested in QEMU

- **Before**: on a VirtualBox machine set to the VMSVGA card (VirtualBox's default for
  Linux guests), or under VMware, EX-OS had only the VESA mode of the BIOS, without
  acceleration.
- **Now**: `/dev/vmsvga.drv` drives the SVGA II card (15ad:0405) at any size at 32 bit, up to
  the card's maximum, without a reboot: `vmsvga.drv -modo 1280x800` now,
  `vmsvga.drv -install 1280x800` at every boot, `-remove` to take it away. This card shows only
  the rectangles it is told about, so a small service stays running beside it. While the desktop
  holds the screen, wserver 0.027 sends it the rectangles it has just drawn. Without the desktop
  (text console, boot) the whole screen is refreshed 20 times a second. The same service is the
  desktop's 2D engine (filling and copying done by the card), as on the SiS and NVIDIA cards.
  `vmsvga.drv -stato` shows the card, the mode and what the service has done; `-2dprova` checks
  the engine. netupdate tells a VMSVGA machine how to turn it on.
- **Tested in QEMU** with `-vga vmware`: tools/prova_vmsvga.sh, the mode at 1280x800, the
  card has read every command, filling and copying with no wrong pixel, the desktop sending its
  rectangles, Alt+F1 giving the screen back to the service. Still to do: the test in
  VirtualBox.

### netupdate installs the sound and network drivers a card needs, and says how to turn on the video one (netupdate 0.061, voce 157) — tested in QEMU

- **Before**: `netupdate -check` updated the files but never looked at the hardware. A machine
  already installed never got a driver for its card: on the test PC .102 the AC'97 sound card
  stayed mute for months with ac97.drv on the CD, because nobody had run `audio -i`.
- **Now**: at every `-check`, after the files, netupdate looks at the PCI cards.
  - **Sound**: when kernel.cfg has no `audio =` and a driver knows the card, the driver is
    fetched if missing, then `audio -i -muto` tests it and writes it.
  - **Network**: a driver written after the install is fetched and turned on at the next boot.
    It is never put beside a card that already works (one card at a time for now): netupdate
    says how to switch instead.
  - **Video**: only instructions, because a mode change wants a reboot. For example
    `bga.drv -install 1280x800` on QEMU and VirtualBox.
  - A card no driver knows is reported with its numbers.
  Each thing is said once. `netupdate -schede` repeats everything without the network.
- **Also**: hwconfig read at most 32 drivers from the CD, which has 35. wifisim, wserver and
  xhci were never probed nor installed (xhci.drv is the USB 3 keyboard's): now there is no cap.
  `nv50.drv -i` answers only for a G80 or later (it said yes to the GeForce 6/7 too).
- **Tested in QEMU**: tools/prova_schede.sh at 32 and 64 bit. A disk installed without a sound
  card, booted with an AC'97 and the standard VGA: ac97.drv fetched, tested and written into
  kernel.cfg; the video says bga.drv and how to turn it on; a second `-check` says nothing.

### QEMU and VirtualBox screens at any size without a reboot: bga.drv (kernel 0.381, voce 155) — tested in QEMU

- **Before**: in QEMU and in VirtualBox (VirtualBox VGA) the screen could only use the modes of
  the BIOS list chosen with svga.drv, and changing one meant a reboot.
- **Now**: `/dev/bga.drv` drives the Bochs display interface that both have. Any width and height
  at 32 bit (width a multiple of 8) up to the card's maximum, at once: `bga.drv -modo 1280x800`.
  `bga.drv -install 1280x800` sets it at every boot, `-modi` lists examples and `-stato` shows the
  card, the maximum and the video memory. Not while the desktop holds the screen. BGA has no 2D
  engine: the acceleration of VirtualBox (VMSVGA) is the next step. Kernel 0.381 allows 16-bit
  access on an odd I/O port, which the interface's data register needs.
- **Tested in QEMU**: tools/prova_bga.sh at 32 and 64 bit (QEMU's screen at 1280x800 and
  1368x768, 1366 refused, a mode too big for the video memory refused). Still to do: VirtualBox,
  on the .102.

### Power off through the firmware's own methods: ACPICA runs _PTS and _S5 (kernel 0.381, acpi.mod 0.001, netupdate 0.060, voce 149) — tested in QEMU

- **Before**: the kernel powered off by finding the `_S5_` package in the DSDT with a byte
  pattern and writing the sleep registers itself. It never ran the firmware's AML, so a
  machine whose BIOS wants `_PTS` before the power goes (a fan, a light or a chipset bit to
  set) did not get it. The bits for nVidia chipsets were written by hand.
- **Now**: ACPICA, the AML interpreter that Linux and the BSDs use (open-acpica, release
  20260930, archive checked against GitHub's digest), is a kernel module, `/dev/acpi.mod`
  (230 KB, on the CDs and disks, not on the floppy). At boot a kernel task reads the tables,
  builds the namespace and runs `_INI`, without delaying the boot. At power off ACPICA runs
  `_PTS(5)` and writes the `_S5` values. If the machine is still on after 3 seconds, the screen
  shows what the registers said and the old way follows. The machine stays in the mode the
  firmware chose until power off: events (power button, lid, temperatures) are a later step.
  `acpi = 1` in `[kernel]` of `/boot/kernel.cfg` is the default, and netupdate 0.060 writes it;
  `acpi = 0` keeps the old way only. `dmesg | grep ACPI` lists the tables and says "namespace
  pronto" with the `_S5` values.
- **Tested in QEMU**: tools/prova_acpi.sh at 32 and 64 bit, on the i440fx and q35 machines.
  QEMU's own tables have no `_PTS`, so the test adds one (tools/prove/acpi-pts.asl as an SSDT):
  at power off it sleeps, stalls, reads memory and writes "PTS5" on QEMU's debug port, and the
  port received it. tools/prova_spegnimento.sh 8 of 8 (power off, reboot and halt with several
  processors). Still to do: the test on the PCs.

### The test PC with a GeForce no longer freezes after an update; back to the previous kernel; a full-size USB key; no white flashes at the login (kernel 0.380, netupdate 0.059, accesso 0.003, exwin.so 0.042) — tested in QEMU and on the test PC

- **Before**: after an update the test PC (nForce MCP73, GeForce GT218) froze at boot.
  netupdate had lost the screen resolution chosen from the card's list, so the machine booted
  in text. Then nv50.drv switched to graphics, and at 64 bit the kernel drew on an address the
  driver's memory did not have: triple fault. There was also no way back to the previous kernel
  from outside the machine, and the USB key did not fit the 64-bit kernel.
- **Now**: kernel 0.380 gives every process the framebuffer that arrives after boot, as the
  32-bit kernel already did. netupdate 0.059 carries the resolution over to the new loader, and
  `netupdate -kernel-precedente [POINT]` swaps kernel.bin and kernel.bin.old and rewrites the
  boot map (from the USB key: `netupdate -kernel-precedente /disk`). The USB key uses the whole
  2.88 MB layout, carries the shared libraries its commands need and can write the ext2 disk.
  The login window no longer flashes white when it repaints: accesso 0.003 draws everything in
  one go (exwin.so 0.042, `ex_draw_children`).
- **Tested**: the freeze reproduced in QEMU with a test driver and gone with 0.380; the USB key
  used on the test PC to bring it back, `-kernel-precedente` tried in QEMU (from the key too); tools/prova_logo.sh 17 of 17 at
  32 and 64 bit with the new login window.

### The file manager shows the free and total space of the disks you choose (filemgr 0.020, kernel 0.379, voce 156) — tested in QEMU

- **Before**: the file manager did not say how much room was left on a disk; one had to open a
  shell and ask.
- **Now**: a second line at the bottom of the file manager, under the folder, says "/: 12,3 GB
  liberi di 40 GB" for every folder chosen in **Opzioni > Spazio dei dischi...** (/ by default; for
  example / and /cdrom). A read-only volume such as a CD says its size and "sola lettura" (kernel 0.379: until
  now a CD's statfs said 0 blocks); a
  folder that is not a mount point says which disk it is on - "/disk/casa (su /disk)"; a
  missing folder says "assente", and so does /cdrom without a CD (on EX-OS a mount point exists
  only while something is mounted there). It is updated at every change of folder, after copies and deletions, and every
  5 seconds (a CD put in or taken out). The list is kept in filemgr.cfg (`disco = PATH` lines).
- **Tested in QEMU**: tools/prova_spazio_dischi.sh at 32 and 64 bit (the root by default with the
  CD's size, / taken away and /disk/casa and /cdrom added from the window, /disk unmounted under
  the open file manager).

### The boot shows the EX-OS logo with a progress bar, then a graphical login (kernel 0.378, login 0.009, accesso 0.001, wserver 0.025, netupdate 0.058, voce 150) — tested in QEMU

- **Before**: the boot printed its messages, and the login was a text prompt on the first
  console; the desktop started only after typing `exwin`.
- **Now**: with `logo = 1` in [kernel] of /boot/kernel.cfg (the default, also when the line is
  missing) the crystal EX-OS logo appears on a night-blue screen with a bar under it that grows
  with the boot: the kernel's steps, then every program started. Then a window asks for user
  and password; the desktop that starts is the user's own (its window server and pm run as that
  user), and Esci brings the login window back. "Riga di comando" goes back to the text login,
  Riavvia and Spegni do what they say. From the live CD the desktop starts directly, as root.
  The messages are not lost: the consoles keep writing them behind the logo and the serial port
  gets them all; Alt+F1..F4 show the text consoles, Esc during the logo means "this time in
  text", a panic always shows the text, and `logo = 0` (or verboseboot = 1) gives back the old
  boot. The kernel does not read PNG: tools/logo-exl.py turns ex_os_logo/exos_logo_trasparente.png
  into /boot/logo.exl, a palette and an LZ4 block like rdboot.lz4 (71 KB; a lighter 31 KB copy
  on the boot floppy). The loader (Stage 2) sets 800x600 for the logo when no resolution was
  chosen; `svga.drv testo` turns that off too. Updated systems get it all from netupdate:
  kernel, loader, logo, the login program, and the `logo = 1` line added to kernel.cfg when it
  is missing - netupdate never touches the keys already there.
- **Tested in QEMU**: tools/prova_logo.sh at 32 and 64 bit - the logo and the growing bar from the
  CD and from a disk installed from the CD, the CD's desktop as root, the login window, mario's
  desktop with mario's server and pm, Esci back to the login, Riga di comando to the text login,
  Esc during the logo to the text login.
- netupdate -verifica says what is missing: kernel older than 0.378, /boot/logo.exl, login,
  accesso, wserver 0.025, the loader without the logo, the `logo` key, kbd.drv 0.013.

### Start menu programs that run as root: ExPackage asks for the password and can save (pm 0.036, exwin.so 0.040, kernel 0.378, voce 152) — tested in QEMU

- **Before**: ExPackage started by a user ran with that user's rights, and its configuration
  could not be saved.
- **Now**: an entry of /exwin/lib/applicazioni.cfg with `<root=1>` asks for the password before
  starting: an administrator (/boot/amministratori) gives his own, and the program runs as root;
  anyone else is told he has no root privileges. The box "Parte da root (chiede la password)" in
  the Applicazioni window sets it; netupdate puts it on ExPackage. The program draws on the
  user's desktop: the kernel lets root write to a user's window server, as its rule always said,
  and the toolkit passes the desktop's server to the programs it starts.
- **Tested in QEMU**: tools/prova_menu_root.sh at 32 and 64 bit - wrong password, right password
  (ps says root), pm stays the user's, the message for a user who is not an administrator.

### Smaller things: the Start menu row under the pointer lights up, no pointer over the screen saver (pm 0.037, exwin.so 0.041, wserver 0.026, salvaschermo 0.002, voci 153 and 154) — tested in QEMU

- **Before**: in the Start menu only the arrow keys showed which row was chosen; the mouse
  pointer stayed over the screen saver.
- **Now**: the row under the pointer lights up as with the arrows, and the arrows go on from
  there; one row is lit at a time. The screen saver hides the pointer (a new "no pointer" shape
  that any window can ask for, EX_POINTER_NONE).
- **Tested in QEMU**: tools/prova_menu_passaggio.sh and tools/prova_salvaschermo.sh at 32 and
  64 bit.

### Process priority: nice and renice, and every exec after the first one of a boot works again at 64 bit; where a thread stands in /proc (kernel 0.377, voci 143 and 144) — tested in QEMU

- **Before**: every process ran at the same priority - `setpriority` failed for anything but 0,
  and there was no `nice`. At 64 bit, the second `exec` after boot and every later one ran the
  new program on the old program's memory tables: a dynamic program died with
  "ld-exos.so: the shared libc; a program runs it, not you", a static one with a page fault (a
  program that runs another with exec, like `nice`, `sudo -s` or a shell's `exec`). A program
  that stood still gave no sign of what its threads were waiting for.
- **Now**: `nice -n N comando` starts a command with a lower priority (root may also raise it),
  `renice -n N pid` changes a running process, all its threads together. The kernel has five
  classes: below 0 high (the drivers'), 0 normal, 1 to 10 low, 11 to 19 idle (it runs only when
  nobody else wants the processor); the number given is rounded to its class. Programs started by
  a program inherit its priority, as on Unix, except those started by a driver. A user changes
  only his own processes and only downwards; more priority, and drivers, only root. The nice is
  field 19 of /proc/PID/stat. For programmers: `getpriority`, `setpriority` and `nice` in the libc
  (static and shared), on the new system call SYS_PRIORITA. The exec fault: the kernel skipped
  loading the new tables when they sat where the previous exec's had been, because it trusted its
  own note of the current tables instead of the processor's; now it asks the processor, at 32
  and 64 bit. And, as on Linux, /proc/PID/task/TID/syscall says the system call a thread is in
  (number, arguments, stack, address; "running" if it is on a processor) and wchan the address it
  sleeps on: to find where LibreOffice stands still.
- **Tested in QEMU**: tools/prova_priorita.sh (nice, nice -n 15 and -5, renice of the shell
  inherited by its children, /proc/PID/stat, a PID that is not there, init refused, three execs
  in a row and an exec of /bin/sh) and tools/prova_proc_fili.sh at 32 and 64 bit.
- netupdate -verifica says when the running kernel is older than 0.377 (reboot after the update).

### Icons in the file manager: big and small icon views, a crystal icon for every type of file, new types from Impostazioni (filemgr 0.019, exwin.so 0.039, pm 0.035, voce 145) — tested in QEMU

- **Before**: the file manager showed files only as rows in columns; what a file was came from a
  list of names written in the program, and a program was "whatever lives in /bin".
- **Now**: Opzioni > Dettagli, Icone grandi, Icone piccole. Big icons are 48 pixels with the name
  under them on two lines (broken at a space, a dot or a dash, "..." when it goes on); small icons
  are 16 pixels with the name beside them, in a grid that fills the width. The view is the same
  for every folder and the file manager remembers it. What the rows do works among the icons too:
  a click chooses, Ctrl and Shift add, the arrows move in the grid, the rectangle starts from the
  space between the icons, the chosen icons drag onto the tree. Fifteen crystal icons for the
  types - folder, file, text, source code, image, audio, video, document, spreadsheet,
  presentation, PDF, archive, program, library, web page - also beside the rows of the details
  view. The type of a file is data, not code: /exwin/lib/tipi-icone.txt says which extensions have
  which icon (/boot/tipi-icone.cfg, the user's, comes first), and Impostazioni > Applicazioni has
  **Nuovo tipo...**: the extensions, the icon chosen among the big icons, and the program that
  opens them; the list of types there shows each type's icon. A program is a file with the x bit.
  For programmers: `ex_list_set_view` (0 rows, 48 or 16 icons), `ex_list_get_view`,
  `ex_list_item_at`, `ex_file_icon`, `ex_file_icon_name`, `ex_file_icon_set`,
  `ex_file_icons_reload` in exwin.so 0.039, also in exwin.bi.
- **Tested in QEMU**: tools/prova_vista_icone.sh (big icons with the type icons, a click and the
  arrow, the rectangle over two icons, small icons, back to details, the view saved) at 32 and
  64 bit.

### The mouse pointer at 48 pixels on large screens or by choice (wserver 0.024, exwin.so 0.039, pm 0.035, voce 139) — tested in QEMU

- **Before**: the crystal pointer was 32 pixels on every screen, small on a wide one.
- **Now**: Impostazioni > Scrivania > Puntatore del mouse: Automatica (48 pixels on a screen wider
  than 1600, otherwise 32), Normale (32), Grande (48). It changes at once and is kept in the
  user's profile (pm.cfg, `puntatore`). For programmers: `ex_pointer_size` in exwin.so 0.039.
- **Tested in QEMU**: tools/prova_misura_puntatore.sh (32 at the start, Grande makes it half as
  big again, Normale brings it back, pm.cfg says so) at 32 and 64 bit.
- netupdate -verifica says when wserver is older than 0.024.

### The boot log on disk, and /tmp in RAM on the live CD (dmesg 0.004, hwconfig 0.010, ramdisk.drv 0.003) — tested in QEMU

- **Before**: the [WARN] lines of the boot scrolled away on the screen; the live CD had no /tmp,
  and programs that want one (Python's tempfile) failed there.
- **Now**: `dmesg -salva` writes everything the kernel said at boot to /boot/avvio.log (root only;
  the one before becomes avvio.log.1), `dmesg -install` puts it in /boot/avvio.sh so every boot
  is kept, and hwconfig adds it by itself. On the live CD a RAM disk of `tmp = 64` MB ([boot] of
  kernel.cfg; 0 = none) is made and mounted on /tmp at boot; the RAM is taken as files are
  written.
- **Tested in QEMU**: tools/prova_tmp.sh (/tmp in RAM at boot, a file written and read back, a
  copy of 800 KB intact, avvio.log and avvio.log.1, dmesg -install on the CD says it cannot
  write) at 32 and 64 bit.
- netupdate -verifica says when dmesg or hwconfig are older.

### Smaller things: labels that stay in their box, a folder of the tree that opens under dragged files, Indietro and Avanti in the file manager (exwin.so 0.039, filemgr 0.019, voci 119, 127, 128) — tested in QEMU

- Labels stay in their box: one line is cut with "...", taller labels wrap on the words
  (EX_NOWRAP cuts every line instead).
- Dragged files held still for a second over a closed folder of the tree open it, as Windows
  does (EXM_DROP_HOVER).
- The tool bar has Indietro, Avanti and Su, Rinomina and Shell too; Alt+Left and Alt+Right go back
  and forward.
- A PC that stays on after `shutdown`: ACPI is off in its BIOS (help shutdown).
- **Tested in QEMU**: tools/prova_rettangolo.sh and tools/prova_barra.sh at 32 and 64 bit.

### Selecting with a rectangle, the folder that lights up under dragged files, and a tool bar in the file manager (filemgr 0.019, exwin.so 0.038, voci 127, 128, 129) — tested in QEMU

- **Before**: several files were chosen only with Ctrl and Shift and a click per row; dragging
  files onto the tree of folders gave no sign of where they would go until they were let go; every
  command was in the menus or in the right button.
- **Now**: in the list of files, pressing the button on empty space, or on the Tipo, Dimensione
  or Data columns, and moving the mouse draws a dotted rectangle: the rows it touches are chosen
  (with Ctrl they are added to the ones already chosen), and the list scrolls when the rectangle
  reaches its edge. A press on the name still drags the rows as before, and a click without
  moving chooses that row alone. While rows are dragged over the tree, the folder under the
  pointer lights up in a colour lighter than a choice, so it is clear where they will land. Under
  the menu a tool bar with crystal icons: Taglia, Copia, Incolla, Cancella, Nuovo file, Nuova
  cartella, Cerca; each acts on the rows chosen, marked or under the cursor, like the menu
  items, shows its name when the pointer rests on it, and is dimmed when there is nothing to do.
  For programmers: `ex_list_set_rubber_column` (from which column a press starts the rectangle)
  and `ex_list_set_drop_target` (a list that lights the row where dragged rows would land) in
  exwin.so 0.038, also in exwin.bi.
- **Tested in QEMU**: tools/prova_rettangolo.sh (rectangle from empty space upwards and from the
  Data column downwards, a click on Data chooses one row, the folder of the tree lights up under
  a dragged file) and tools/prova_barra.sh (the hint on Cancella, Copia and Incolla into another
  folder, Nuova cartella) at 32 and 64 bit.
- netupdate -verifica says when exwin.so is older than 0.038, the file manager older than 0.019
  or the bar's icons are missing.

### Esegui and Esegui nella shell in the file manager: a program or a script runs from the right button, alone or in a Terminale that stays open (filemgr 0.018, term 0.003, exwin.so 0.037, voce 146) — tested in QEMU

- **Before**: a program or a `.sh` script seen in the file manager could only be opened with
  the program of its type; running it meant opening a shell and typing its path.
- **Now**: on a file that can be run (an x bit, a name ending in `.sh`, or an ELF program) the
  right button has two more items after Apri. **Esegui** starts it by itself in its own folder:
  a desktop program opens its windows, a script runs with `/bin/sh`. **Esegui nella shell** opens
  a Terminale in the file's folder that runs it, writes `-- fine, codice N --` with how it ended,
  and stays open with a shell, to read what it wrote and go on. On other files the two items are
  not there. For programmers: `ex_terminal_create` (exwin.so 0.037, also in exwin.hpp as
  `Terminal` and in exwin.bi) makes a terminal whose program gets arguments, and the Terminale
  takes them too: `term /bin/sh -c "comando"`.
- **Tested in QEMU**: tools/prova_esegui.sh all checks passed at 32 and 64 bit (no Esegui on a
  text file; Esegui and Esegui nella shell on a script, which runs in its folder both times; the
  Terminale shows its output and the exit code, and its shell answers afterwards in the same
  folder; no fault).
- netupdate -verifica says when exwin.so is older than 0.037 or the file manager older than 0.018.

### EXCell, FreeCell for EX-OS, and a celebration at the end of every won game (exklondike 0.002, exspider 0.002, voce 147) — tested in QEMU

- **Before**: the card games were EXKlondike and EXSpider, and a won game ended with the
  "Hai vinto" dialog and nothing else.
- **Now**: **EXCell**, the FreeCell solitaire, in Giochi next to the others with its crystal
  icon: four free cells, four foundations, eight columns; moving several cards at once as many as
  the free cells and empty columns allow; the safe cards go to the foundations by themselves;
  numbered deals from 1 to 1000000, the same as the classic FreeCell (deal 1 starts with JD 2D
  9H JC), F3 to pick one; undo with Ctrl+Z, statistics and series. And **a won game ends with a
  celebration**, a different one per game: in EXKlondike the four foundations turn into four
  roses of cards that draw their petals and fly away; in EXSpider the cards fly in a widening
  circle and vanish at the edges; in EXCell the cards gather in the middle, tremble, a flash,
  and they explode with sparks. A click or a key ends it at once. The motion follows the clock:
  a slow PC sees fewer frames of the same celebration, all of it. The three games take
  `-festa` (the deal solved at once, to see the celebration), EXCell also `-partita N`.
- **Tested in QEMU**: tools/prova_festa.sh all checks passed at 32 and 64 bit (the cards move, spread over the table and stop on the dialog; EXCell deal 1 with its eight columns; no fault).
- netupdate -verifica says when excell is missing or EXKlondike/EXSpider are 0.001.

### Python gets decimal, readline, uuid and dbm; five shared libraries more (mpdecimal, readline, gdbm, libuuid, libintl) — tested in QEMU

- **Before**: CPython 3.15.2 on EX-OS lacked `_decimal`, `readline`, `_uuid` and `dbm`: the
  libraries they stand on were not ported.
- **Now**: five shared libraries in the sysroot and in the system, at 32 and 64 bit, from
  verified archives: **mpdecimal 4.0.1** (libmpdec.so.4, `decimal` at C speed), **readline 8.3**
  with its official patches (libreadline.so.8, libhistory.so.8: line editing and history in the
  Python prompt), **gdbm 1.26** (libgdbm.so.6 and libgdbm_compat.so.4: `dbm.gnu` and `dbm.ndbm`),
  **libuuid** from util-linux 2.42.4 (libuuid.so.1: `uuid` without spawning programs) and **libintl**
  from gettext 1.0 (libintl.so.8, for programs that speak other languages; LibreOffice uses it).
  Built by tools/mpdecimal-exos, readline-exos, gdbm-exos, libuuid-exos, libintl-exos. The libc
  learnt what they asked for: `dprintf`/`vdprintf`, `sysconf(_SC_HOST_NAME_MAX)`,
  `getlocalename_l`, `EDEADLOCK`, `math_errhandling`.
- **Tested in QEMU**: tools/prova_python.sh all at 32 and 64 bit, with the new checks decimal, readline (history written and read back), uuid and dbm (gnu and ndbm). The live CD has no /tmp: the test gives TMPDIR on its disk.

### The boot no longer stops on an empty or silent CD drive (kernel 0.376) — tested in QEMU

- **Before**: with `/cdrom = cd0` in [mount] of /boot/kernel.cfg, the installed system could stay
  still on the mount of the CD when the drive was empty or did not answer: seen in VirtualBox
  without an ISO inserted. The IDE waits counted the timer, which inside the kernel stands still
  while interrupts are off: a wait of 30 seconds could last for ever.
- **Now**: every IDE wait (busy, data ready, DMA) is measured on the processor's clock, the same
  stopwatch AHCI already used (kernel/include/crono.h). The automatic mounts of a CD have a
  deadline: `mount_attesa = 15` seconds by default in [kernel] of kernel.cfg. A drive that does
  not answer in time is left alone, the mount is skipped with a line in the log, and the boot
  goes on. A mount cut halfway by the deadline is taken back, not left half done. An empty drive
  says "nessun disco nel lettore, montaggio saltato" as before.
- **Tested in QEMU** at 64 bit, system installed from the 0.376 ISO: empty IDE drive and empty
  AHCI drive (boot to the login), CD inserted (mounted), and a CD slowed to one command a
  second with `mount_attesa = 1` ("il lettore non ha risposto entro 1 s, montaggio saltato",
  both at rdboot and at PASSO 13d, boot to the login). The VirtualBox hang could not be
  reproduced here: to be seen on the user's VirtualBox.
- **If it happens again**: help problemi, "L'AVVIO SI FERMA SUL MONTAGGIO DEL CD".

### The Start menu as a tree (pm 0.034, netupdate 0.057, voce 140) — tested in QEMU and on the test PC

- **Before**: the Start menu was /exwin/lib/applicazioni.txt, one line per program with a single
  level of groups ("Internet/Exilla | path | icon"), at most 48 entries in 8 KB, one program that
  started by itself (`@avvio`), and the "Applicazioni del menu..." window was a flat list.
- **Now**: the menu is a tree in /exwin/lib/applicazioni.cfg, with the tags the user chose:
  `<submenu=Name>` (also inside another, at any depth), `<program>` with `<programname=>`,
  `<programpath=>`, `<programicon=>`, `<programram=MB>`, `<autostart>` or `<autostart=seconds>`
  (as many programs as wanted, each with its delay) and `<hiddenprogram>` for programs that start
  by themselves or by file type without being in the menu. No caps: entries, groups and levels as
  many as needed. A group inside a group opens a list beside its own, from the keyboard too
  (arrows, Enter, Esc). Impostazioni > Sistema > "Applicazioni del menu..." is a tree (drag to
  move) with the card of the chosen entry: name, program and icon with Browse, the preview of the
  menu row, memory, "starts by itself after N seconds", "hidden"; written with Save or Apply. The
  old applicazioni.txt becomes the .cfg the first time (pm when exwin starts, netupdate on
  -check), with the user's entries and their `@avvio`; the old one stays in
  applicazioni.txt.old. netupdate puts and takes the packages' entries in the tree and, when the
  system publishes a new menu, brings back the user's programs and choices (hidden, autostart).
  The reader and writer are the same in exwin.so (`ex_appmenu_*`) and in netupdate. netupdate
  0.057 fixes the menu even when there is nothing to download (with 0.056 a machine already up
  to date was left without the packages' entries).
- **Tested**: tools/prova_menu_albero.sh 4 of 4 at 32 and 64 bit (autostarts in order, a three-level menu from the keys, rename and hidden in the window, the file saved); the reader and writer with 30 host tests under AddressSanitizer. On the test PC (.253, 64 bit): kernel 0.375, pm 0.034, the old applicazioni.txt turned into applicazioni.txt.old and the 3 package entries (VLC, Exilla, Exbird) in the .cfg, netupdate -verifica all fine.

### Windows resizable from every side (wserver 0.023, exwin.so 0.036, voce 142) — tested in QEMU

- **Before**: a window could be resized only from the grip in the bottom-right corner; the border
  is one pixel wide and could not be taken with the mouse. The crystal arrows for the sides were
  already there (voce 139) but never showed, except the diagonal on the grip.
- **Now**: every resizable window is taken by its four sides and four corners, in an invisible band
  4 pixels outside the frame, as in Windows 10 (the user's choice: the program loses no room and
  needs no change). The pointer becomes the crystal arrow of that side: left-right, up-down,
  diagonal \ or /. Pulling the left or top side moves the window and keeps the opposite side
  still; the edge follows the mouse from where it was taken, without jumps. In desktop programs:
  MDI child windows with EX_RESIZABLE are taken the same way (the program gets EXM_SIZE on
  release) and the edge between two grid columns shows the left-right arrow. The tree tells which
  branch was opened or closed (`ex_tree_event_item`).
- **Tested**: tools/prova_lati.sh 13 of 13 at 32 and 64 bit (the seven pointer shapes recognised in the photos, the sizes the programs got, where the windows end up); tools/prova_ridimensiona.sh (grip and keys) as before; tools/prova_albero.sh 10 of 10.

### The tree: branching items like the Start menu, with folders, icons and drag and drop (exwin.so 0.035, voce 140) — tested in QEMU

- **Before**: a desktop program had no branching list: to show groups inside groups (the Start
  menu, folders) it had to draw them on its own.
- **Now**: the "tree" control (also "albero"): items with children and no maximum number, folders
  that open and close with the small triangle or a double click, icons, the wheel and the scroll
  bar. From the keyboard: arrows, Right opens, Left closes or goes up to the parent, Enter
  activates, a letter jumps to the item starting with it. If the program allows it
  (`ex_tree_allow_drag`) an item is moved by dragging it into a folder or after another item. The
  functions are `ex_tree_*` (add, insert, remove, text, the program's data, icon, expand, select,
  parent, first child, next, move), also in exwin.hpp and exwin.bi. It is the first piece of voce
  140: the Settings window for the Start menu will use it.
- **Tested** in QEMU at 32 and 64 bit: tools/prova_albero.sh (finestreprova -a, a tree like the
  Start menu driven with keys and mouse: open, go down, activate, double click, letter, drag an
  item into an empty folder, close with the triangle) 9 out of 9.

### Grids connect to MariaDB and to CSV files, the password outside the program (exdb.so, voce 141) — tested in QEMU

- **Before**: the grid kept its data in memory; to read it from a database or a file a program had
  to write all of it on its own.
- **Now**: the new library /exwin/lib/exdb.so. An address picks the provider:
  `mariadb://server/database` (MariaDB or MySQL, with libmariadb.so.3 from
  `netupdate -install:mariadb-connector`, opened only by who uses it) or `csv:/path/file.csv`; a new
  provider is a library of its own, exdb_<name>.so. The password is not in the program:
  `ex_db_open_profile("shop")` reads address, user and password from $HOME/.config/exdb/shop.cfg,
  and refuses the file if other users can read it. `ex_grid_bind(grid, db, "articles")` (a table or
  a SELECT) takes columns, types and rows; `ex_grid_save` writes changes, new rows and deleted rows
  in one transaction. If someone else changed one of those rows meanwhile it writes nothing and
  says so; a SELECT without the primary key is read only. A CSV file is written again whole, but
  not if it changed meanwhile.
- **Tested** in QEMU at 32 and 64 bit: tools/prova_exdb.sh (MariaDB 11.8 in the virtual machine,
  profile, table, save, someone else's change refused with nothing written, read only, CSV with
  quotes, unknown provider) 23 of 23.

### The grid: rows and columns like a spreadsheet in desktop programs and in exide (exwin.so 0.034, exide 0.031, voce 141) — tested in QEMU

- **Before**: to show data in rows and columns a program had only the list, one line of text per
  item, no columns, nothing to type into.
- **Now**: the "grid" control (also "griglia"): column headers and row numbers as in LibreOffice or
  Excel, the grid's name above if wanted, each column with its type (text, integer, decimal, date,
  yes/no) and width, which can also be changed by dragging the header's edge. You type in the cell
  (Enter, F2 or double click; Esc cancels), a value of the wrong type does not go in, 2,75 becomes
  2.75 and 3/12/2026 becomes 2026-12-03; Space flips the yes/no boxes; Ctrl+C and Ctrl+V with tabs
  like spreadsheets, adding the rows needed. Rows and columns have no fixed number. The program
  hears about the chosen or changed cell and the clicked header, and can refuse a value before it
  goes in (ex_grid_on_change: 0 accepts). In exide the Grid tool: the columns are written in the
  colonne property (Nome:testo:120, Pezzi:intero, ...), and the Changed event generates the
  function already with return 0.
- **Tested** in QEMU: tools/prova_griglia.sh (a user's keys and mouse: typing, wrong values,
  the program's refusal, dates, decimals, check boxes, double click, header, dragged edge, Ctrl+V)
  13 of 13 at 32 and 64 bit; tools/prova_exide_griglia.sh (exide draws the grids, the generated code
  compiles without warnings, the saved project keeps rows and columns) 24 of 24 at 32 bit.

### A driver that execs gives the hardware back; port windows have no fixed number any more (kernel 0.375) — tested in QEMU

- **Before**: the check the user asked for on kernel 0.374 (one card, one driver) found three faults
  with a new test. A driver that exec'd a plain program left it its ports (the program, no driver,
  read them) and the card stayed held: a new driver got EBUSY. A port window refused because there
  was no room stayed held anyway. And there were at most 8 windows per program.
- **Now**: after exec the new program starts with nothing, as at birth: no ports, no cards held, no
  IRQ, direct port access closed at once. ioport_bind finds room first and claims after, and the
  windows are a list that grows.
- **Tested** in QEMU at 32 and 64 bit with 4 processors: tools/prova_hw_proprieta.sh (exec from a
  driver, 64 windows, a driver dead of a fault and the new one restarting, 15 rounds of 4 drivers on
  the same ports in the same microsecond: always exactly one wins) 5 out of 5.

### Gmail login in Exbird opens in the browser: web addresses go to the chosen program, Exilla when installed (netupdate 0.055) — to be tested

- **Before**: with Gmail the account wizard stayed on "Waiting for authorization in login popup"
  (the user, on the PC). Thunderbird 161 opens Google's OAuth2 login in the system browser and waits
  for the answer on 127.0.0.1; in Gecko the question "which program opens https:?" was on only with
  GTK, on EX-OS the answer was always nobody. Also the logs of Exilla and Exbird wrote the code of
  every key pressed (addresses, passwords).
- **Now**: Gecko asks EX-OS (Settings > Applications, tipi.txt): Google's login and the links in a
  letter open in the program chosen for the address. netupdate 0.055: a catalog package names the
  types it opens (`tipi = http: https:` for Exilla); `-install:exilla` writes them in /boot/tipi.cfg
  only if the user had not chosen one, `-remove` takes them away. The logs say a key came, not which.
- **Tested** in QEMU at 64 bit: Exbird opens Google's login page in the system browser (EXBrowser).
  On the test PC with Exilla and a real Gmail account: the login works (not with the profile of the
  first attempts: help problemi says how to redo it).

### res_query and /lib/libresolv.so.2: DNS records beyond addresses (MX, SRV, TXT), Exbird's account wizard no longer spins forever — tested in QEMU

- **Before**: the libc asked the DNS only for addresses (getaddrinfo). There was no res_query and no
  libresolv: Exbird asks the MX records of the mail domain when an account is added, its worker could
  not find the library, and "Looking up configuration" spun forever (the user, on the PC).
- **Now**: res_query, res_search, res_querydomain, res_mkquery, res_send and their res_n* forms,
  dn_expand, dn_comp, dn_skipname, ns_get16/32 in the libc, as glibc does since 2.34; any record type,
  the whole answer, over TCP when it does not fit UDP; `<resolv.h>` and `<arpa/nameser.h>`.
  /lib/libresolv.so.2 names the libc, for programs that open it by name. Same DNS server, same retries
  and checks as getaddrinfo. Also: the Exilla and Exbird launchers write their log again and show the
  "loading" box (exwin.so 0.033 ex_spawn_big, exilla 0.010, exbird 0.002).
- **Tested** in QEMU at 32 and 64 bit with the real network: tools/prova_resolv.sh (MX, TXT and SRV of
  gmail.com, a missing name, dn_comp/dn_expand, dlopen of libresolv.so.2) all right.

### Exbird, the mail program: Thunderbird for EX-OS under its own name, installed apart (voce 137) — tested in QEMU and on the PC

- **Before**: Thunderbird 161 ran in the tests only; the netinst did not carry it, the window said
  "Thunderbird Daily", and the formatting bar of a new letter had 7 empty buttons.
- **Now**: `netupdate -install:exbird` installs Exbird in /exwin/app/exbird (about 330 MB) and puts
  "Exbird (posta)" in Start > Internet; `-remove:exbird` takes it away. "Thunderbird" and "Firefox"
  are Mozilla's trademarks: a build changed by us has its own name and pictures, Exbird (a crystal
  sparrow) and Exilla (a crystal fox), made at every build by tools/branding-exos.py. Neither is
  part of the base system: each user chooses. The empty buttons: every Gecko toolbar was white text
  on white, because EX-OS had no colours for -moz-headerbar; now ExWin's dialog grey and black.
- **Tested** in QEMU at 64 bit (mail received and sent, copy and paste, all the format icons) and on
  the PC with the MCP73: installed from the local server, the check passes, the menu line is there.

### Crystal mouse pointers: a text beam over text, an hourglass while a program loads (wserver 0.022, exwin.so 0.032, attesa 0.007, voce 139) — tested in QEMU

- **Before**: the pointer was a small white arrow of 8x12 pixels drawn by hand inside the window
  server, the same everywhere.
- **Now**: the user's crystal pointers (exwin/icon/exos-cursori.zip: their C module, their shapes
  and colours), redrawn smooth - no steps, round edges, a soft shadow - plus the hand and the
  resize arrows: the arrow on the desktop and the frames, the text beam over text areas, boxes and
  the Terminal, the diagonal arrows on the resize grip, arrow and small hourglass on the whole
  screen while a big program loads, and the turning hourglass over the "loading" box. Each window
  tells the server where its text controls are, and the server picks the shape by itself: no
  message at every mouse move. Programs choose a shape with `ex_window_pointer` and
  `ex_pointer_busy`. Restart ExWin after the update.
- **Tested** in QEMU at 32 and 64 bit: tools/prova_puntatori.sh 6 of 6 (arrow, text beam, frame,
  busy, hourglass over the box, the hourglass turns); the clipboard test 10 of 10.

### VLC from the menu opens its own window with its menus; desktop programs know the text is UTF-8 (vlcapri 0.002, exwin 0.003, voce 138) — tested on the test PC

- **Before**: Avvio > Multimedia > VLC opened only the file dialog and then a VLC with no interface:
  the launcher (`vlcapri`) was older than the Qt interface (voce 85) and did not use it. And Qt
  programs said "using Latin-1 for conversion, iconv_open failed": with no `LANG` they could not
  tell the character set, and read file names as Latin-1 (an accented name would not open).
- **Now**: the menu entry starts `vlc -I qt`, VLC's own window with its menus, with the file if
  one is given ("Open with"); without the Qt plugin it plays as before and says how to get it. The
  ExWin session sets `LANG=C.UTF-8` when it is missing (the console stays CP437): the character
  set only, no language. Restart ExWin (exit from the desktop, then `exwin`) after the update.
- **Tested** on the test PC: VLC from the menu, with its interface. Qt test 14 of 14 at 32 and 64
  bit, and with `LANG=C.UTF-8` the iconv warning is gone.

### One card, one driver: a second program no longer resets a card already in use (kernel 0.374, e1000 0.007, ne2k 0.006, pcnet 0.006, nforce 0.018, rtl8169 0.007, sis900 0.022) — tested in QEMU

- **Before**: `netdetect -c` on a system whose network was already up started a second driver for
  the same card. It took the registers, laid its own DMA rings into the card, reset it, and only
  then found the network service taken and exited: the card went on writing frames into memory
  given back to the system, and the network received nothing more until a reboot.
- **Now**: the driver checks first; if the service is already there it says so and leaves the card
  alone. And the kernel (0.374) enforces it for every driver, present and future: the ports and
  MMIO windows of a card belong to the first program that takes them, a second one gets `EBUSY`
  and `dmesg` names the owner ("rifiutato, la scheda e' gia' del processo N"). The PC's own ports
  (PCI configuration 0xCF8, VGA, keyboard controller and EC, CMOS, ISA DMA) and the legacy area
  0xA0000-0xFFFFF stay common; the video drivers, `dpms`, `sonda` and `mappa` declare their
  windows shareable (`IOPORT_CONDIVISA`, `MMIO_CONDIVISA`, `mmio_map_condivisa`). The `-l` and
  `-d` modes of `nforce` and `rtl8169` read the card only with the driver stopped, and say so.
  The kernel writes down the bytes asked, not whole pages: on the test PC the EHCI (256 bytes at
  0xfce7ec00) took the page of the OHCI next to it, and `ehci` 0.006 now maps its 256 bytes.
  `netupdate` 0.054 rewrites a fragmented `kernel.new` while the volume has room (it stopped at 6).
- **Tested** with `DOPPIO=1 tools/prova_ritardo_rete.sh 32 e1000`: the second driver exits, 25
  answers out of 25 in 0-30 ms. With `MAPPA=1` (`mappa.drv 00:03.0` while the network runs) the
  kernel refuses the e1000's window at 64 bit and the ne2k's ports at 32 bit, and the network goes
  on; `prova_appunti` 10 of 10 at 32 and 64 bit. The same test measured voce 133: in QEMU the
  490 ms delays seen with the ne2k come from QEMU's user network (the capture shows the answer
  reaching the card late), not from EX-OS. On the test PC (nforce) the 60-110 ms were the way to
  8.8.8.8: a Linux PC on the same network takes 63-79 ms to it, and with the router as DNS EX-OS
  answers in 0-10 ms. **Tested on the test PC** too: kernel 0.374, USB 2.0 and 1.1 both up.

### A new kernel is written in one piece: a write takes a free run in any group before the holes (ext4.mod 0.011, voce 134) — tested in QEMU

- **Before**: on the test PC `netupdate` wrote `/boot/kernel.new` up to six times, and every wrong
  round printed "spezzato in piu' di 12 intervalli": the boot sector follows the kernel in at most
  12 pieces. ext4.mod 0.009 looked for a free run of blocks only in the group of the file and,
  without one, took that group's one-block holes, even with whole free groups elsewhere.
- **Now**: as mballoc on Linux, a run long enough in the file's group, then in the other groups
  (those with too few free blocks are skipped without reading their bitmap), and the holes only
  when no group has the run. Still one write of the bitmap per reservation.
- **Tested** with `tools/prova_frammenti.sh` at 32 and 64 bit: a fifth volume (ext2 1 KB, the holes
  in the first group, a free run in the last) gets a file of 512 blocks in 1 piece (before: in the
  holes); on the other four volumes, when the run is used up, the holes are still taken, and
  e2fsck is clean everywhere. `netupdate -verifica` says if the module running is older.

### Copy and paste between all programs, Exilla and Thunderbird included; the open/save dialog takes a name with one click and starts in your folder (wserver 0.021, exwin.so 0.030, exide 0.030, voce 135) — tested in QEMU

- **Before**: text copied in Exilla could not be pasted in another program, and the other way round:
  the ExWin programs shared a 4 KB clipboard of their own (a shared memory zone of exwin.so, gone
  with the last graphic program), and Gecko kept a private one in memory. The open/save dialog
  started from `/` in exide, and one click on a folder did not show its name.
- **Now**: the window server keeps the clipboard (`WIN_MSG_APPUNTI_*` in `win_proto.h`): UTF-8 text
  of any length, the same for every program, and it stays after the program that copied has
  closed. exwin.so 0.030 talks to it (`ex_clipboard_set`, `ex_clipboard_get`, the new
  `ex_clipboard_take`), and so does a new Gecko widget clipboard (`widget/exos/nsClipboard`) in
  Exilla and Thunderbird. The Terminal pastes with Ctrl+Shift+V and Shift+Ins, and (exwin.so
  0.031) selects with the mouse: drag, or double click on a word, and it is copied on release;
  Ctrl+Shift+C or Ctrl+Insert copy it again.
  The open/save dialog (exdlg): one click puts the name of a file or folder in the name box; a
  double click, or Open/Save/Enter on a folder, walks into it; only a file closes the dialog.
  Without a proposed path it starts from the last folder used in the program, the first time from
  your folder (HOME); Esc cancels; folders with more than 256 entries are listed whole. exide
  0.030 works from HOME, and "Open project" proposes the last folder used instead of `/`.
- **Tested** with `tools/prova_appunti.sh` at 32 and 64 bit (10 of 10: short text, 300000 bytes, from a
  second thread, read by another process after the copier exited, emptied; in the Terminal a
  double click and a drag, read back from the console), and in QEMU: copied in
  one ExEditor and pasted in another; the dialog of exide from HOME, a click on a folder, Enter.
  `tools/thunderbird-exos/prova.sh` pastes into Thunderbird and copies back out of it. That test
  found that in every text box of Exilla and Thunderbird Ctrl+A went to the beginning of the line:
  Gecko took Emacs's keys on EX-OS (Ctrl+A, Ctrl+E, Ctrl+K...). Now it has the keys of a PC, as on
  Windows: Ctrl+A selects all, Ctrl+Insert copies, Shift+Insert pastes, Shift+Delete cuts.

### Programs find more of what Linux gives them: file dates, ppoll, network interfaces, the filesystem type (kernel 0.373, voci 103 and 85) — tested in QEMU

- **Before**: `touch`, `utime`, `utimes` and `futimens` did not change the dates of a file (there was
  no kernel call to write them), `ppoll` did not exist, `sigpending` always answered "nothing
  pending", `getifaddrs` and `if_nameindex` were missing (Qt's QNetworkInterface was off), and
  `statfs` had no `f_type` (Gecko 161, the base of Thunderbird, checks a font file's volume with it).
- **Now**: the kernel call `SYS_TEMPI` writes the access and modification dates on ext2/3/4
  (ext4.mod 0.010) and FAT, with the permissions of Linux (explicit dates only for the owner or root,
  "now" for whoever can write); the libc has `utimensat`, `futimens`, `utime`, `utimes`, `futimes`,
  `lutimes`. `SYS_PPOLL` waits with the signal mask of the wait in one step (a signal the mask lets
  in, already pending, interrupts at once). `sigpending` tells the true pending signals.
  `getifaddrs`, `if_nameindex`, `if_nametoindex` and the `SIOCGIF*` requests list `lo` and `eth0`
  with address, mask and MAC. `statfs`/`fstatfs` with Linux's `f_type` numbers; `explicit_bzero`.
- **Tested** with `tools/prova_tempi.sh` (checked with debugfs, e2fsck, fsck.fat),
  `tools/prova_ppoll.sh`, `tools/prova_interfacce.sh` and `tools/prova_statfs.sh` at 32 and 64 bit.

### Semaphores between processes and inotify: Qt's QSystemSemaphore, QSharedMemory and QFileSystemWatcher work (kernel 0.373, voce 85) — tested in QEMU

- **Before**: a semaphore could only wait inside one program: the kernel's wait matched sleepers by
  virtual address, which two processes see differently. `sem_open` did not exist and
  `sem_init(..., pshared=1, ...)` answered ENOSYS, so Qt built without QSharedMemory and
  QSystemSemaphore. And no program could be told that a file changed: Qt's QFileSystemWatcher
  looked at the folders once a second.
- **Now**: the kernel waits between processes by the physical address of the word, only on memory
  shared between processes. Those pages never go to the swap, so the address cannot change under a
  sleeper. On this the libc builds `sem_init` with `pshared`, `sem_open`, `sem_close` and
  `sem_unlink` (a named semaphore is a named shared memory zone). inotify is in the kernel:
  `inotify_init1`, `inotify_add_watch`, `inotify_rm_watch`, and the events of Linux (create, delete,
  modify, attributes, open, close, rename with its cookie, the watched file deleted or moved).
  After every change that works the VFS tells the watchers; nothing costs while nobody watches.
  `poll` and `FIONREAD` work on it (and FIONREAD on pipes too). The queue holds
  `inotify_eventi` events (kernel.cfg, 16384 by default), then one IN_Q_OVERFLOW, as on Linux.
  And System V IPC, which Qt includes on every Unix and PostgreSQL, Apache and PHP use: `ftok`,
  `shmget`/`shmat`/`shmdt`/`shmctl`, `semget`/`semop`/`semtimedop`/`semctl` (all the operations of
  a `semop` or none, SEM_UNDO given back at a normal exit), on the same named zones: a segment or a
  set lives while some process holds it.
- **Tested** with `tools/prova_semafori.sh` (a named semaphore between two processes, 1000 posts
  and waits across them, one with pshared after a fork) and `tools/prova_inotify.sh` (21 steps on
  ext2 and FAT, a blocking read and a poll woken by another process, then e2fsck and fsck.fat) and
  `tools/prova_sysv.sh` (11 steps, segments and semaphores across fork and exec) at 32 and 64 bit.

### Logging into the Firefox account works: localStorage and indexedDB have their space (kernel 0.372, voce 131) — tested in QEMU

- **Before**: the Firefox account page said "Local storage and cookies are required". localStorage
  and indexedDB failed with QuotaExceededError: `statvfs` answered zero free space, and Firefox gives
  every site a share of the free space of the profile's disk, so the share was 0.
- **Now**: the new kernel call `SYS_STATFS` gives the true size, free and available blocks and inodes
  of ext2/3/4 (minus the blocks reserved for root) and of FAT; `statvfs` and `fstatvfs` use it. And
  `mkdir` of a folder that already exists answers EEXIST first, as on Linux (it was EBUSY on the root
  of a mounted disk, and Firefox stopped making `storage/` there).
- **Tested** with `tools/exilla/prova-memoria-locale.sh` at 32 and 64 bit: cookie, localStorage,
  sessionStorage, indexedDB, and after a reload the values are still there.

### Names resolve at the first try: a lost DNS answer is asked again (libc, voce 132) — tested in QEMU

- **Before**: in Exilla a site often needed two or three tries. The resolver of the libc (the one of
  `getaddrinfo`, used by Firefox) gave up at the first timeout: one lost answer, or one slower than
  2 seconds, and the name "did not exist".
- **Now**: three attempts, waiting 2, 3 and 5 seconds; a name that really does not exist (NXDOMAIN)
  is not asked again. The question has a random identifier, and only an answer from the server
  asked, from port 53, to the same question counts: someone else's datagram does not use up an
  attempt.
- **Tested** with `tools/prova_dns.sh` at 32 and 64 bit: a DNS of the test loses the first question,
  or answers after 2.5 seconds, and the name resolves all the same.

### Programs keep their folders in the user's profile, not in / (sh 0.018, exilla 0.009, voce 132) — tested in QEMU

- **Before**: root on the console and over telnet had `HOME=/` (from `/boot/kernel.cfg`), and the
  programs made their folders in the root of the disk: `/.local`, `/.config`, `/security_state`.
- **Now**: the shell turns `HOME=/` into `/root` for root when `/root` exists (on the CD it does not,
  and it stays `/`); `cd` with no argument goes to `$HOME`; `getpwuid` no longer takes `/` as a
  home; Exilla without `HOME` uses the user's own folder.
- **Old folders** left in `/` by earlier versions are not deleted: remove them by hand if you like
  (`rm -r /.local /.config /security_state`).

### Writing on a fragmented ext2/3/4 disk costs fewer disk commands (kernel 0.372, ext4.mod 0.009, voce 123) — tested in QEMU

- **Before**: on a disk full of one-block holes every new block of a file wrote the bitmap and the
  group descriptor again; files over 4 MB rewrote their second-level pointer block at every block.
  The file lock stayed taken for seconds, and the whole system waited (Firefox's first start).
- **Now**: the reservation is a list (the first free run long enough, or else the free blocks where
  they are), written once; the upper pointer level is remembered. A long hold of the lock is
  followed in the log by its split: reads, writes, file data, flushes.
- **Tested** with `tools/prova_frammenti.sh` (four fragmented volumes, e2fsck clean, the copy
  identical) and the ext2/3/4 tests at 32 and 64 bit.

### Every program starts in the user's folder (exwin, pm 0.033, filemgr 0.017, voce 124) — tested in QEMU

- **Before**: the programs started from the Start menu began in `/`, the folder ExWin started
  from; the file manager opened on `/`, and so did the Open and Save dialogs.
- **Now**: ExWin and the Program Manager go into the user's folder (`$HOME`, `/root` for root)
  before starting the rest, so every program starts there: if the user pinco opens the file manager
  they see `/home/pinco`. The file manager with no argument opens `$HOME`; the Open and Save dialogs
  and those of Archivi start from the program's folder instead of `/`.
- **If the folder is missing** ExWin and pm say so in the log and stay where they are.
- **Tested** with `tools/prova_partenza_shell.sh` at 32 and 64 bit.

### The shell has history and line editing in the Terminal and over telnet too (sh 0.017, exwin.so 0.029, voce 125) — tested in QEMU

- **Before**: arrows, history and line editing were there on the console only; in ExWin's Terminal
  and in a telnet session you typed a line and that was it.
- **Now**: there too Up and Down scroll the commands already given, Left and Right move the cursor
  in the line, Home and End (or Ctrl+A and Ctrl+E) go to the start and the end, Del and Backspace
  erase, Ctrl+C drops the line, Ctrl+D on an empty line closes as before.
- **The Terminal** of exwin.so sends the arrows, Home, End and Del as an xterm does.
- **Limit**: in the Terminal and over telnet an accented letter in the middle of the line moves one
  byte at a time.
- **Tested** with `tools/prova_partenza_shell.sh`, `tools/prova_telnet.sh` and
  `tools/prova_telnet_fine.sh` at 32 and 64 bit.

### The file manager opens a shell in the folder shown (filemgr 0.017, voce 126) — tested in QEMU

- **Now**: "Apri una shell qui" (open a shell here) at the bottom of the right-button menu (in the
  list and in the tree) and in the File menu opens a Terminal with the shell already in the folder
  shown.
- **Tested** with `tools/prova_partenza_shell.sh` at 32 and 64 bit.

### The Start menu has rows with the icon in a small button and the name beside it, and a triangle on the groups (exwin.so 0.029 menuitem, pm 0.032, voce 122) — tested in QEMU

- **Before**: every entry of the Start menu was a button as wide as the menu, the icon and the
  name inside it, and the groups ended in "...".
- **Now**: the icon sits in a small square button on the left, the name beside it on the menu's
  background, and a group has a small triangle pointing right at the end of its row. The whole row
  lights up under the pointer, when pressed or when chosen with the arrows; the names stay in a
  column even when an entry has no icon. With the icons turned off only the names are left.
- **For every program**: it is a new control of exwin.so, `"menuitem"`, with `EX_SUBMENU` for the
  triangle. It behaves as a button (press and release, Space).
- **Tested** with `tools/prova_menu_avvio.sh` at 32 and 64 bit: the icon in its square, the
  triangle on the group and none on «Esci», the name beside the button, with and without icons.

### Firefox goes full screen, YouTube included: wserver takes the frame off an open window (wserver 0.020, exwin.so 0.028, voce 121) — tested in QEMU and on the test PC

- **What was wrong**: YouTube's full screen button left the video in the window, with frame and
  title, under the taskbar: wserver could not take the frame off a window that was already open, and
  Firefox's widget treated full screen as maximized.
- **Now**: wserver 0.020 has `WIN_MSG_TELAIO`: full screen (no frame, the whole screen, above the
  taskbar), back as before, or no frame where it stands. A full-screen window stays on top while the
  focus is its own, of its program or of a window opened after it; switching program brings the
  taskbar back. exwin.so 0.028 offers it to every program as `ex_window_frame(f, modo)`, and
  Firefox's widget uses it for the DOM full screen (YouTube), F11 and Esc.
- **Tested** with `tools/prova_telaio.sh` at 32 and 64 bit (five steps, photographs and colours) and
  `tools/exilla/prova-schermo-intero.sh`: a click asks `requestFullscreen` as YouTube's button does,
  the page gets 800x600 with no frame or taskbar, Esc and F11 go back and forth. On the test PC YouTube's videos go full screen.

### Firefox starts sooner: libraries and omni.ja are read when needed, symbols through hash tables, no more freezes at start (kernel 0.371, voce 120) — tested in QEMU and on the test PC

- **What was slow**: at the first map of a library EX-OS read the whole object (libxul, 310 MB with
  Firefox's code) and omni.ja (50 MB) before a line of Firefox ran, and the loader looked up every
  symbol by walking the whole table of every module. Linux and Windows map them and read only the
  pages the code touches.
- **Now** (kernel 0.371, `/lib/ld-exos.so`): symbols are found through `DT_GNU_HASH` (a bloom filter
  and a few comparisons) or `DT_HASH`; a file mapped without writing and the whole read-only pages of
  a library come from the file cache at the first touch (`kernel/mm/zone.c`), with 128 KB read around
  the missing page in one request and the neighbours already in the cache mapped with it, as Linux
  does. A page the cache already has costs no file lock.
- **A freeze found while measuring**: with two processors Firefox could stop the whole system at
  start (3 starts out of 8 in QEMU): two threads waiting for the same file yielded to each other
  while holding the kernel's lock, and processor 0 (clock and disk) never got in. Now yielding always
  lets the other processors through: 0 freezes in 10 starts.
- **Measured** in QEMU with `tools/exilla/prova-avvio.sh` (each round from a fresh disk): first start
  90-159 s (before: 104-304 s), second start 24-74 s (before: 36-95 s); three tabs take 774 MB
  (before: 784). The first start still waits on the disk while Firefox writes its profile: every
  write on ext4 goes to the disk at once. On the test PC (.253, 26/11) the user: Exilla as fast as
  Linux and Windows on the same machine. `tools/prova-dl` at 32 and 64 bit all right.

### The file manager hides dot files and extensions on request, and dragged rows show a sheet beside the pointer (filemgr 0.016, exwin.so 0.027, voce 114) — tested in QEMU

- **Opzioni > Visualizzazione**: show the hidden files and folders (starting with `.`), and show the
  extension (off: `nota` instead of `nota.txt`). On by default, as before; kept in
  `~/.exwin/config/filemgr.cfg`. Only the view changes: copy and delete still take hidden files.
- **Dragging rows** out of the list: a sheet with lines beside the pointer, three sheets one over the
  other with more than one row chosen or marked with the space bar. The pixels under it are kept
  and put back, nothing is redrawn at every move (`ex_list_set_drag_count`, new in exwin.so).
- **Tested** by `tools/prova_visualizza.sh` at 32 and 64 bit: the list with the choices off and on,
  the window of the menu, one sheet, three sheets, gone when released.
  See [the desktop manual](scrivania.md#the-file-manager).

### Exilla plays video and sound again with several processes, YouTube included (exos-media.js) — tested in QEMU

- **What was wrong**: since exilla 0.008 (Firefox with several processes) no video or sound
  played, not even YouTube; a local file said "Failed to open media". The page's process hands
  video to the RDD process and audio to the utility process, and in Gecko's StaticPrefList.yaml
  both are on for XP_LINUX and off in the `#else`: Gecko for EX-OS is XP_EXOS. With one process the
  parent decodes by itself, so it worked before.
- **Now**: `tools/exilla/exos-media.js` goes into Exilla's `defaults/pref` and turns the RDD process
  on (audio too, since `media.utility-process.enabled` is locked by Gecko). The lasting fix is in
  the patches: XP_EXOS beside XP_LINUX in the seven media prefs, in the next Gecko build.
- **Measured**: `tools/exilla/prova-media.sh`, now with several processes as Exilla runs it
  (`UN_PROCESSO=1` is the old one-process run, which is why it never saw this): the 8 files, Ogg,
  FLAC, MP3, AAC, VP8, VP9, AV1 and H.264, play at 32 and 64 bit.
- **Right away, without updating**: `EXILLA_UN_PROCESSO=1`.

### ExWin has a screen saver: a text or a circle after the minutes chosen, the screen switched off by dpms.drv (salvaschermo 0.001, pm 0.031, voce 116) — tested in QEMU

- **Where**: Impostazioni > Video, under the screen modes and a line, group *Salvaschermo*: the type (*Nessuno*, *Scritta*,
  *Cerchio*), after how many minutes (1-60), the text, and when to switch the screen off
  (`dpms.drv`, root only). **Prova** starts it at once, **Applica** saves in `pm.cfg`.
- **Scritta**: the text crosses the screen, every pass with its own side, height, size and colour.
  **Cerchio**: a circle bounces on the edges, from 200 pixels across to a dot and back, until its
  trail covers the screen; then again in another colour.
- **It ends at the first key, click or mouse move**, counted by the kernel for the whole machine
  (`attivita_da()`), so the mouse over the bar counts too.
- **Tested** by `tools/prova_salvaschermo.sh` at 32 and 64 bit: started by hand (both types) and by
  pm after a minute of nothing; the photo shows the saver over the bar, and the desktop back
  after one mouse move. See [the desktop manual](scrivania.md#the-screen-saver-impostazioni--video-pm-0031-voce-116).

### Firefox with many processes takes half the memory and no longer closes with three tabs (kernel 0.368-0.370) — tested in QEMU

- **What was wrong** (`debug/bug_FIREFOX001`): every Firefox process made its own copy of omni.ja
  (106 MB, the libc copied a file to map it) and of the code of the 277 MB executable. With 8-11
  processes that is 1.3-1.5 GB; when the RAM ran out, programs also took the pages the kernel
  needs for its page tables, and the browser closed whole.
- **0.368**: programs no longer take the last 8 MB of the first 64 (`riservakernel` in
  /boot/kernel.cfg): when the RAM runs out the program asking stops, the kernel stays sound.
- **0.369**: the read-only pages of an executable are in one copy for the whole machine
  (`kernel/mm/filecache.c`); pages nobody maps go back when the RAM is needed.
- **0.370**: `mmap` of a file without writing is done by the kernel with those same pages, so
  omni.ja is in RAM once.
- **Measured** (QEMU, 2 GB): Firefox just started 1312 -> 683 MB, three tabs 1476 -> 716 MB at
  32 bit; 1399 -> 760 and 1580 -> 804 MB at 64 bit. Three heavy sites with 1536 MB: before, the
  browser closed; now 11 processes alive, 0 errors. A second process reads almost nothing from
  the disk.

### ExWin wears the classic theme: warmer panels, two-ring relief, shaded buttons (exwin.so 0.026, wserver 0.019) — tested in QEMU

- **What**: the first step of `debug/implementazione_TEMA001`, with the theme the user chose,
  "classico rifinito" (`debug/grafica/tema_01_classico.png`). The theme engine (`lib/exwin/extema.c`)
  and the ten themes are now inside exwin.so; the classic one paints the controls.
- **How it looks**: panels of a warm grey (0xD4D0C8 instead of 0xC0C0C0), buttons with a shaded face
  and a relief of two rings, focus shown with dots, antialiased check boxes and radio buttons,
  scroll bars, tabs, menus and headers in the theme's colours. The window frames of the server have
  the same grey and a bold title.
- **What does not change**: sizes, rows, the caret, where a click lands, the fonts (TrueType and
  UTF-8 still written by the toolkit). Programs need no change; one that paints part of its window
  itself asks `ex_tema_colore(EX_TC_FONDO)` (exide, pm, exeditor, EXBrowser, archivi, orologio and
  fontprova do).
- **For the tests**: the active title bar is 0x314D8B and the grip in the corner 0x484848, colours
  nothing else uses (`tools/misura_finestre.py` and six tests updated).
- Not yet: the shaded title bar and the engine inside the server, choosing the theme in Settings.
- Tested in QEMU at 32 and 64 bit: prova_finestre, prova_ridimensiona, prova_riduci,
  prova_tasti_sistema, prova_exbrowser_misura, prova_exide_scelta.

### Kernel 0.367 and the network: su, terminals, shared memory and the kernel log have an owner; signed updates; sshd, TCP and DNS against blind attacks — tested in QEMU

- **Why**: the reports in `debug/` (24-25 November) listed holes a user, a web page or a
  machine on the network could use. Each one is now in `debug/in_lavorazione` with a STATO
  section: what is done, what is left, what needs a decision.
- **su and sudo**: every wrong password costs a second, and from the third in a row the kernel
  does not even look for a while (1, 2, 4... up to 300 seconds); the right one or 15 quiet
  minutes reset it. sudo says "troppi tentativi sbagliati".
- **Terminals**: every `/dev/pts/N` has an owner and mode 0620, as on Linux; login gives it to
  whoever logs in. `fchown` and `fchmod` work on terminals.
- **Named shared memory** (`shm_apri`, `shm_open`): an owner and a mode, 0600 unless the creator
  says otherwise; until 0.367 anybody attached to anybody's windows and clipboard.
- **Descriptors sent over unix sockets** have a ceiling per user (RLIMIT_NOFILE, at most one per
  128 KB of RAM): ETOOMANYREFS instead of eating the kernel's memory.
- **dmesg and text mode**: root and whoever sits at the console; from telnet or ssh, `sudo dmesg`.
- **netupdate 0.053**: `versione.txt` is signed (ed25519), with a series and a 30-day expiry;
  nothing is touched if the signature is missing or wrong. The ed25519 of the system checked
  only messages up to 448 bytes: fixed.
- **sshd 0.004**: every field read within the packet, Terrapin closed (strict key exchange), a
  client that drops no longer blocks the next login.
- **ip.drv 0.029**: random initial sequence numbers and ports, blind RST, SYN and ACK refused
  (RFC 5961, challenge ACK), three new counters in `ipcfg`; `ipcfg -d` sets the DNS by hand.
  The DNS resolver believes only the server it asked, from port 53, about the question it asked.
- **TLS**: keyUsage, extendedKeyUsage, pathLen and nameConstraints in the certificate chain.
- Tested in QEMU at 32 and 64 bit: prova_permessi, prova_ssh with malformed packets,
  prova_tcp_cieca (a fake host sending raw frames), prova_verifiche, make prova-excert 31 of 31.

### exeditor saves without destroying the file, exide chooses more controls at once, EXBrowser cookies as today's browsers, USB sticks refuse short transfers — tested in QEMU

- **exeditor 0.010**: saving writes `name.exed~` beside the file, waits for the disk, and only
  then puts it in place: a full disk or a stick pulled halfway leaves the old file. Lines of any
  length (they stopped at 255), DOS line ends and the last newline kept as they were, a file with
  zero bytes opens only to look at, Undo no longer cuts lines at 511.
- **exide 0.028-0.029**: closing the source editor, the compiler, the libraries or the project
  card no longer leaves the designer grey; dragging redraws only the canvas. More controls at
  once, as in Visual Basic: Ctrl+click, Shift+click, a rubber band on the empty form, Ctrl+A,
  Esc, arrows (Shift: the grid), Ctrl+arrows for the size, Del, copy and paste of the group.
- **EXBrowser 0.034**: no cookie for a public suffix ("com", "co.uk", "github.io") or for an IP
  address, a script cannot touch an HttpOnly cookie, an http page neither makes nor overwrites a
  Secure one, `__Secure-` and `__Host-` names must be true (make prova-biscotti 75 of 75).
- **USB storage** (uhci 0.008, ehci 0.005, ohci 0.012, xhci 0.007): a read or write the device
  does only in part is an error, tried once more; before, the filesystem got the previous read's
  bytes instead. Disks over 2 TB are used up to 2 TB instead of being seen empty; configuration
  descriptors are read within their length.
- **exwin.so 0.025**: `ex_update_rect`, to hand the server one rectangle.

### Firefox's frozen shared memory is read-only for real (kernel 0.366, voce 115) — tested in QEMU

- **Why**: Firefox hands its content processes some memory "frozen", read-only. On EX-OS that
  handle was a plain copy of the descriptor: a content process could map it for writing and
  change memory the main process trusts.
- **`open("/proc/self/fd/N", O_RDONLY)`** of a memory descriptor is now the same memory
  read-only, as on Linux, and never with more access than the original.
- **Pages mapped from a read-only descriptor stay read-only**: `mmap` and `mprotect` for
  writing answer EACCES (before, `mprotect` made any shared page writable), the size does not
  change, and a program that writes there dies of a page fault.
- **Exilla** makes its frozen handle that way (patch of `ipc/glue/SharedMemoryPlatform_posix.cpp`).
- Tested in QEMU at 32 and 64 bit: unixprova 82 of 82 (prova_permessi 14 of 14),
  Firefox with more processes loads the page.

### How long the file lock waits for the disk (kernel 0.364-0.365, voce 117) — tested in QEMU and on the test PC

- **Why**: on the test PC a `stat("/")` waited up to 1.8 s while the CD was read, and 345 ms
  behind the disk. Before choosing a cure: is it the device or the kernel's own work?
- **The block layer counts device time**, commands and sectors (every disk command, FLUSH CACHE
  and every packet to an optical drive), and the file lock says, for its long holds, how much of
  them was the device. The line `VFS 1s: ...` is at debug level: `loglevel = 4` in
  `/boot/kernel.cfg` shows it.
- **At boot the disk's APM level is in the log** (`ATA: ... APM acceso, livello N`).
- **Measured on the test PC**: the long holds are 98-100% device time. Reading 64 KB from
  the CD takes 1.4-1.9 s (the drive spinning up again), a 4 KB read from the disk 355 ms after a
  pause (APM 128: the heads unload), sync and the ext4 journal 600-750 ms of FLUSH CACHE. The
  cure is queued (voce 117).

### Mounting over an empty folder (kernel 0.363) — tested in QEMU and on the test PC

- **Why**: the test PC had an empty `/cdrom` folder on its disk, and the boot refused to mount
  the CD there with a red line: `VFS: '/cdrom' esiste gia': montaggio rifiutato`.
- **Now** a disk mounts over an existing folder when it is empty, as on Linux: nothing gets
  hidden. After `umount` the folder is there again as it was.
- **A folder with something in it, or a file**, is still refused, and the message says so.
- **The parent lists the name once**, and it shows the mounted volume.
- Tested in QEMU at 32 and 64 bit on FAT and ext2: an empty folder is mounted over and comes
  back after `umount`, a full one is refused.

### Disks in PIO no longer stop the system; optical drives on AHCI (kernel 0.362, voce 117) — tested in QEMU and on the test PC

- **Why**: on the test PC (NVIDIA MCP73, disk in PIO at 12 MB/s) every other program waited
  50-100 ms while Firefox's files were read, and the clock lost 30-90 ms every second.
- **The cause, measured**: not the disk turning interrupts off. Processor 0 receives the interrupts
  and waits for the kernel's lock with them off, and the PIO copy kept that lock for the whole
  command. A new line in the log says it, once a second, when the holds over 10 ms add up to
  50 ms (`BKL 1s: ...`, who took it and with which call).
- **The PIO copy** now lets the other processors in every millisecond, as the wait for the disk
  already did. In QEMU in PIO with 4 processors: from 40 long holds a second to none, four
  parallel reads and writes with the right sha256 at 32 and 64 bit.
- **An idle processor** no longer falls asleep holding the kernel's lock (an interrupt between
  letting it go and `hlt`).
- **On the test PC the real DMA is AHCI**: `ahci -s` keeps it (`ahci = 1` in `/boot/kernel.cfg`).
  126 MB read cold in 8 s, and the others no longer notice: sleep 14 ms, pipe 0, clock lost 0.
- **Optical drives on AHCI ports**: the PACKET command through the controller, DMA for reads.
  Before, the drive was left alone, and on the test PC it went dead with the switch to AHCI: the
  boot waited 5 s on it (`timeout BSY sul canale 3`). Now it passes to AHCI with the disk and
  reads a CD at 3.7 MB/s. After the switch the controller's IDE channels are not asked again.
- **The root on the CD that holds the system**: with two drives the kernel took the first CD
  that read, even a data disc.

### Firefox uses the programs of the system: Show in folder, the program of each file type, the ExWin file dialog (exwin 0.024, pm 0.030, kernel 0.361, voce 118) — tested in QEMU

- **Why**: a downloaded file could not be shown in its folder, Firefox knew no program for any
  type of file, and Save as and the upload button did nothing.
- **What Firefox asks**: on Linux every "programs of the system" path goes through one service
  (`nsIGIOService`). On EX-OS it now answers from the program manager's file types
  (Impostazioni > Applicazioni), through `exwin.so`:
  - the program of each type and its name; changing it from Firefox changes it for the system;
  - **Show in folder** opens the file manager on that folder.
- **The file dialog**: Save as and `<input type=file>` open the ExWin dialog through
  `/exwin/bin/scegli` (new), which prints the path chosen.
- **exwin.so 0.024**: opening a folder starts the program of the folder type (`/`, the file
  manager); **pm 0.030** shows it as "cartelle".
- **Kernel 0.361**: a program started from a second thread died at once: `exec` did not load the
  new program's thread pointer into the processor. Found with `tools/prove/forkfilo.c`.
- **Test**: `tools/exilla/prova-sistema.sh`, 5 of 5 at 32 and 64 bit.

### Loading a big program no longer freezes the mouse and the rest of the system (kernel 0.360, voce 117) — tested in QEMU

- **Why**: while Firefox started for the first time, everything moved in jerks, the mouse too.
  It was not Firefox using the CPU: two global locks were held for a long time by the loading.
- **Measured** with `tools/prova_ritardo.sh` (new): a probe (`tools/prove/ritardo.c`) sleeps 5 ms,
  does a `stat("/")` and sends a byte through a pipe, each in its own thread, while Firefox starts
  cold from a disk slowed to 12 MB/s (64 bit, 2 processors).
- **The file lock**: Firefox reads its `omni.ja` whole with one `read()`, and every other file
  operation in the system waited behind it, up to **5.6 s**. Now `read` goes in pieces of 256 KB
  and lets the lock go between them: worst `stat` **49 ms**.
- **The kernel lock**: loading a `.so` read the whole object inside one system call without ever
  letting another processor into the kernel (335 ms). Now it yields every 64 KB: worst sleep
  **56 ms** instead of 521, the pipe 69 ms instead of 418.
- **In the log**: a line when the file lock is held over 500 ms, or a processor holds the kernel
  over 100 ms, with the PID and its last system call.
- **On disks in PIO** (the test PC) the wait for the disk no longer spins without yielding: to be
  measured on the test PC.

### Keyboard, mouse, sound and screen belong to who sits at the console; ports under 1024 to root (kernel 0.359, voce 111 step 4b) — tested in QEMU

- **Why**: any user, even one logged in over telnet, could read the keyboard, move the mouse,
  play sound, map the screen or open a window on someone else's desktop, and open port 80.
  The rule chosen: keyboard, mouse, sound and screen only for root and for the user logged in at
  the console; wserver only for its own user and root; ports under 1024 only for root.
- **Kernel 0.359**:
  - `ipc_filtro(IPC_FILTRO_CONSOLE)` / `ipc_filtro(IPC_FILTRO_MIO)`: a driver says who may write to
    its mailbox; the kernel answers `EPERM` to the others and writes the first three refusals in
    the log ("IPC: PID ... non puo' scrivere a PID ...");
  - `console_utente`: login (root only) says who sits at which of the five consoles, and clears
    it at logout; a login over a pty (telnet, ssh) does not count. Every console counts, so the
    desktop keeps its devices after Alt+F1;
  - `fb_map` refuses who does not sit at the console.
- **Drivers**: kbd 0.012, mouseser 0.004, sis 0.015, nv40 0.006, nv50 0.012, dpms 0.003, ac97 0.005,
  sb 0.004, es1371 0.004, hdaudio 0.008, uhci 0.007, xhci 0.006, ohci 0.011 (the USB ones when they
  serve a mouse) for the console; wserver 0.017 for its own user.
- **Ports**: ip.drv 0.028 refuses a port 1..1023 to anyone but root (`EACCES`), and so does
  `bind()` in the libc, before asking. httpd binds port 80 as root and serves as uid 100;
  telnetd, sshd and dhcp start as root; MariaDB, Valkey and php-fpm are above 1024.
- login 0.007, sh 0.016 (leaves the keyboard cooked at exit).
- Tested: `tools/prove/consoleprova.c` (15 checks, step 10 of `tools/prova_permessi.sh`, 14 of 14)
  and `tools/prova_console_utente.sh` (mario logs in at the console, starts ExWin, nobody refuses
  him, the console is empty after exit: 4 of 4), at 32 and 64 bit. Firefox with more processes
  still passes `tools/exilla/prova-processi.sh` at 32 and 64 bit.
- Not there yet: the parallel port and the WiFi card are not filtered; a USB controller that
  serves a mouse is filtered whole; a different user reached with `su` at the console is refused.
  When the user logs out, a desktop left running on console 4 stays on screen but gets no keys
  and no mouse (to be decided: close it at logout).

### Firefox with more processes, as on Linux: unix socket pairs, descriptors that travel, memory that is a descriptor (kernel 0.358, exilla 0.008, voce 115) — tested in QEMU

- **Why**: on unsplash.com Firefox still closed, now in Gecko itself: in one process a Navigation API
  traversal (closing a photo goes back through `navigation.back()`) sends an IPC message to a
  content process that does not exist, and reads at 0x28 (`CheckPermitUnloadRequest::Run`,
  `dom/ipc/WindowGlobalParent.cpp`). It is a Firefox bug of the single-process mode, still in
  Mozilla's code; with more processes, as on Linux, that path is never taken. Firefox ran in one
  process because EX-OS lacked what Gecko's IPC needs.
- **Kernel 0.358**:
  - `socketpair(AF_UNIX, SOCK_STREAM)`: two ends made by the kernel, each of them two pipes (one
    for each direction), so they are inherited by fork and exec, dup'ed, polled and closed like a
    pipe; `send`/`recv`/`sendmsg`/`recvmsg` on them, `MSG_DONTWAIT` too;
  - `SCM_RIGHTS`: the descriptors sent with `sendmsg` arrive with the byte they went with, as new
    numbers of the receiver; the kernel closes them when nobody can receive them any more, or when
    `read()` takes their byte; `MSG_CTRUNC` when the receiver has room for fewer;
  - `shm_open(SHM_ANON)` and `memfd_create`: memory that is a kernel descriptor, grown by
    `ftruncate`, mapped `MAP_SHARED` by `mmap`, the same pages in every process that holds it;
  - `fstat` of a pipe says `S_IFIFO` (it said ENOSYS), of a socket end `S_IFSOCK`.
- **exilla 0.008** starts Firefox with more processes; `EXILLA_UN_PROCESSO=1` goes back to one.
- Tested: `tools/prove/unixprova.c` (70 checks, step 9 of `tools/prova_permessi.sh`, 13 of 13) at
  32 and 64 bit; `tools/exilla/prova-processi.sh` at 32 and 64 bit: 8 child processes, the page loads;
  Firefox in one process still passes `tools/exilla/prova-primotab.sh` (8 of 8).
  On the test PC at 0.358: `unixprova` 70 of 70; Firefox on unsplash.com there: still to do.
- Not there yet: `shutdown` on a socket end, `SOCK_SEQPACKET`, `MSG_PEEK` (Gecko uses none);
  a descriptor sent over its own pair and never received is not collected; the read-only copy of a
  shared memory that Gecko hands out is a plain copy (it matters with the sandbox, which is off).

### At a crash the kernel writes who called: up to 48 callers from the stack (kernel 0.357) — tested in QEMU

- **Why**: Firefox on the test PC fell with a page fault at 0x28, and the kernel gave one caller
  out of the stack: its frames are big, half of the words it found were constants in the same
  segment, and the line was cut at 120 characters after nine values.
- **Kernel 0.357**: up to 48 values in 64 KB of stack, the ones that point into the program's own
  segments (code addresses, never data), on lines that fit the log, whole addresses at 64 bit.
  `addr2line -f -e <program> <addresses>` turns them into the chain of calls.
- Tested: `tools/prove/pilaprova.c` falls after five calls with 6 KB frames; step 8 of
  `tools/prova_permessi.sh` finds its four callers and main, at 32 and 64 bit.

### Firefox no longer closes on pages full of images: fcntl F_DUPFD_CLOEXEC copies a shared memory descriptor — to be tested on the test PC

- **On the test PC Firefox closed by itself on unsplash.com**. Its last line: `IPDL protocol error:
  Shared memory PlatformHandle is not safe to map`. Gecko checks with `fstat` that a shared memory
  handle is as long as it says, and it was not.
- **The cause, measured on the test PC**: Gecko clones a handle with `fcntl(fd, F_DUPFD_CLOEXEC,
  0)`. For a descriptor of `shm_open` the libc made a copy only for `F_DUPFD`, and to every other
  command it answered 0, "fine": the "copy" was descriptor 0, the standard input. `fstat` of it said
  the wrong size, and closing the copy closed the standard input. `tools/prove/shmfili.c`, which now
  copies half of its handles the same way: `la copia di 3 e' 0`, 20 of 20.
- **The fix**: `F_DUPFD_CLOEXEC` on a zone is a real copy, as `F_DUPFD` was.
- **Found on the way, not the cause**: the libc's table of `shm_open` zones had no lock. When it
  grew while other threads used it, one descriptor could end up on a zone of another thread
  (`fstat dice 53248, chiesti 57344` with 8 threads keeping 64 zones each). Now every function of
  those descriptors is under one lock; the table grows outside it.
- Tested: `shmfili` in QEMU at 32 and 64 bit on 4 processors (step 7 of `tools/prova_permessi.sh`).
  Firefox on unsplash.com on the test PC: still to do.

### The sender of every message is stamped by the kernel; only root uses the network card (kernel 0.356, voce 111 step 4) — tested in QEMU and on the test PC

- **Measured on the test PC first** (`tools/prove/reteprova.c`, kernel 0.355, as uid 1000): an
  ordinary user sent a raw frame on the wire (INVIA) and took the next frame of somebody else
  (RICEVI). REFERTO made the driver, which is root, write a file where the request said.
- **Kernel 0.356**: every message carries the uid and gid of its sender, stamped at `ipc_send`;
  `ipc_recv_chi` (SYS_IPC_RECV_CHI, 275) gives them with the header. `IpcMessage` is unchanged.
  No more asking the uid of a PID afterwards, when it may belong to someone else.
- **The card drivers** (e1000, ne2k, pcnet, rtl8169, sis900, nforce, ar5k, wifisim) take INVIA,
  RICEVI, ANNULLA and REFERTO only from root (-EPERM); INFO and the counters stay open, like
  `/sys` on Linux. **ip.drv**: the address and the card (IP_MSG_CONFIG, IP_MSG_LINK) only from
  root: dhcp, ipcfg and wifid. **pci.drv**: switching a device on or off only from root.
- **No fixed ceilings in the IPC**: a mailbox grows past its 4 slots when a sender finds it full,
  up to `ipccoda` in `kernel.cfg` or 1/1024 of the RAM, all of them together under 1/16; the names
  table grows past 128, up to one name per 4 KB of RAM.
- Tested: `tools/prova_permessi.sh` 11 of 11 at 32 bit (ne2k) and 64 bit (e1000): the card as
  uid 1000 with 0 holes, root still downloads from the host, the stamp, 60 senders that no longer
  wait, 200 names of one user. On the test PC at 0.356: reteprova 0 holes of 8 (2 with 0.355),
  codaprova 4 of 4.

### Users really apart: a closed folder is closed, /tmp has the sticky bit (kernel 0.355, voce 111) — tested in QEMU and on the test PC

- **Measured on the test PC first** (`tools/prove/permprova.c`, as root going down to uid 1000):
  inside `/root/privata` 0700 an ordinary user listed, stat-ed, read a 0644 file and cd-ed. The
  kernel looked only at the final file.
- **Kernel 0.355**: `x` on **every** folder of a path (open, create, delete, rename, truncate,
  chmod, exec, stat), `r` to list a folder, `x` to `cd` into it. **The sticky bit**: in a 1777
  folder only the owner of a file, of the folder or root take a name away (EPERM), as on Linux.
  Root does not pay the extra checks.
- **ext4.mod 0.007**: chmod kept only the nine bits, so the 1777 of `/tmp` never reached the disk
  (it was 0777). setuid/setgid stay out: exec does not honour them.
- **install 0.013, login 0.006**: `/root` and the homes 0700, `/home` 0755. **ls 0.004** writes
  `t`/`T` for the sticky bit and "permesso negato" for a closed folder; the `cat` of **sh 0.015**
  says "permesso negato" and gives status 1 (until 0.014 "file non trovato" and 0).
- **Installed machines**: netupdate's check puts `/root` 0700 and `/tmp` 1777 right by itself and
  names the homes the others can read (their owner decides).
- Tested: `tools/prova_permessi.sh` (disk installed from the CD, permprova with 0 holes and 0
  "stricter than Linux", the check that repairs) 7 of 7 at 32 and 64 bit; an ordinary user with
  home, files, `cd`, ExWin and pm. Found on the way: after the move to `~/ex_os` the 32-bit `.d`
  files still named `build/...` and make no longer saw header changes (the 32-bit CD had kernel
  0.354 with ext4.mod 0.355): rewritten.

### The third-party clones stay in MEGA and are put back by the scripts (tools/ripara-cloni.sh) — tested on this PC

- **MEGA syncs files, not git.** The clones at the root (apr, apr-util, httpd, libexpat,
  mariadb-server, mesa, php-src) arrived without their symbolic links (10 in mesa, 1 in
  libexpat, 2 in the duckdb of mariadb-server), with the modes MEGA likes, and once without
  `.git`. A `git diff` for a patch then carried deleted links and mode changes, and
  `aggiorna-sorgenti.sh -clone` refused the clone.
- **`tools/ripara-cloni.sh [NAME]`** (`-n` only says): a missing folder is cloned again at the
  commit written in `tools/cloni.txt` (in git, so it travels with MEGA); a missing `.git` is made
  again from that commit **without touching the files**, so the EX-OS work shows up as changes;
  `core.fileMode false`; the `+x` git knows; the missing links. Submodules too. A file sitting
  where a link should be, and different from its target, is only reported.
- `aggiorna-sorgenti.sh -clone` and the PHP build call it by themselves; the mesa patch recipe
  starts with it. mariadb-server is now a clone of `tools/sorgenti-terzi.txt`.
- **`exos/include/ncurses.h` of the 64-bit tools CD was a link** to `curses.h`, left over from
  25/10: `su-cd.sh` wrote through it with `cp` and it stayed, then `cp -a` took it to
  `dist/netinst_64`. Now a copy; `su-cd.sh` copies with `--remove-destination`, and
  `mknetinst.sh` turns any link into a copy (a broken one stops it).
- Tested: libexpat copied as MEGA does (no links, 600, with and without `.git`, folder gone) and a
  repository with a submodule, every case back to only the EX-OS changes; the 7 real clones
  unchanged (`git status` as before).

### The build's own trees live outside the source tree, in ~/ex_os (tools/fuori.sh) — tested on this PC

- **In the folder synced by MEGA only the sources, the finished ISOs and netinst/netinst_64 stay.**
  The cross toolchains and third-party builds, the objects at 32 and 64 bit, the QEMU disks and
  the load-test results are in `<home of the user>/ex_os/cross_build`, `build`, `build-64`,
  `dischi`, `stress/risultati`. **No links**: the Makefile and the scripts use `$EXOS_FUORI`
  directly (MEGA gave errors on links).
- **The user is the one who builds**: `SUDO_USER`, then `id -un`, the home from the password
  database; another user gets their own `~/ex_os`. `EXOS_FUORI=/elsewhere` moves the whole thing.
  `tools/fuori.sh` prints it and makes the folders; the Makefile calls it first, every script
  finds it by itself with the same rule (one line at the top), so it works without make too.
- 670 paths in 157 scripts rewritten, plus the Makefile; patches and the `build/` folders of
  third-party sources (`$SRC/build/config.guess`) are not touched.
- On this PC `~/cross_build` became `~/ex_os/cross_build`; the old absolute paths written inside
  its text files (specs of the cross gcc, `.pc`, Firefox's objects) are rewritten, dates kept.
  Checked: `make kernel`, the 64-bit cross gcc, `bash -n` on every script touched.

### Firefox on /lib/ld-exos.so: AAC and H.264 play again (voce 105) — tested in QEMU

- **Firefox is linked on `/lib/ld-exos.so` like every other program**, at 32 and 64 bit: `dlopen`,
  `getenv` and the loader are the system's, not a copy of the `libc.a` of 16/11 inside `firefox`.
  That old loader did not open the FFmpeg `.so` rebuilt on the shared libc, so `small-shot.m4a`
  (AAC) and `gizmo.mp4` (H.264) said "Failed to open media".
- **`tools/exilla/prova-media.sh` 8 out of 8 at 32 and at 64 bit**: Ogg Vorbis, FLAC, MP3, AAC,
  VP8, VP9, AV1 and H.264.
- **The build toolchain has the shared libc**: the sysroots of `exos-cross` and `exos-cross64` in
  `cross_build` were still at 18/11, without `ld-exos.so`. They are the ones of voce 105 now, and
  the `specs` link `-lc` with `-shared` too.
- **Rust at 32 bit is PIC** (`tools/rust-exos/i686-unknown-exos.json`, `"relocation-model": "pic"`,
  as at 64 bit): with `environ` in the shared library, the static std put its address in the text and
  `ld` refused Firefox ("read-only segment has dynamic relocations").
- **`prova-media` waits for the boot jobs before `audio -i`**: typed while ehci, ohci and sis.drv
  were still ending, it came back without a word and Firefox had no sound card
  ("Can't get cubeb context").

### Two threads no longer get the same descriptor, SQLite no longer says disk I/O error (kernel 0.354) — tested in QEMU

- **The kernel is preemptible, and the descriptor table belongs to the whole program.** Between
  "this slot is free" and "this slot is mine" the timer could switch to another thread of the same
  program, which chose the same number. A failed `open` of the second then freed the slot under the
  first: `close` and `fstat` answered EBADF and SQLite said `disk I/O error`
  (`tools/prova_sqlite_io.sh`, 4 threads: 6 runs out of 6 with 0.353).
- **Now `fd_libero` chooses and takes the number together, with interrupts off**, and the table
  grows the same way. `open`, `pipe`, `dup`, `F_DUPFD`, the pty and the sockets all go through it.
  With 0.354: 6 runs out of 6 without a single error, at 32 and 64 bit.
- **At 64 bit the window was open since 0.352**, when system calls started running with interrupts
  on; at 32 bit always.
- **The Exilla tests with a disk made on the host** (`prova-media`, `prova-lampi`, `prova-gecko`,
  `prova-webgl`, `prova-primotab`, `prova-aggiornamento`) make root's files with `fakeroot`: since
  0.339 `stat` tells the real owner, and Firefox run by root with a `$HOME` of the host's uid 1000
  left at once ("as root in a regular user's session is not supported").
- **`tools/prova_sorgenti.sh`**: repository A stays whole now that the sources archive is over
  16 MB.
- **`LD_DEBUG=libs`** in the loader: every name looked for, every path tried and how it went, and
  the `dlerror` of a failed `dlopen`, on stderr (see [Writing a shared library](sviluppo.md#the-rules)).
- **AAC and H.264 in Firefox**: the Firefox of the test still had inside it the `libc.a` of
  16/11, with the loader of before, and did not open the FFmpeg `.so` rebuilt on the shared libc.
  Relinked the same day: see the entry above.

### Impostazioni > Applicazioni: the program of every type of file and address (pm 0.029, exwin 0.023, voce 109) — tested in QEMU

- **A fourth tab in Impostazioni**: **Applicazioni**. A group (Immagini, Testi e documenti,
  Pagine web, Audio, Video, Archivi, Indirizzi), one row per type, `.png  immagini`,
  `http://  exbrowser`; **Scegli il programma...** and **Predefinito**. The choice counts at the
  next double click in the file manager and on the desktop. See
  [the desktop manual](scrivania.md#which-program-opens-which-file-impostazioni--applicazioni-pm-0029).
- **The choices go to `/boot/tipi.cfg`**, read before `/exwin/lib/tipi.txt`: that one is a system
  file, and netupdate rewrites it. `tipi.txt` gains groups (`[Immagini]`) and addresses (`http:`,
  `ftp:`, `smb:`), plus `.txt`, `.odt`, FLAC, Ogg and video files (VLC); a toolkit older than
  0.023 skips the new lines.
- **One reader, in the toolkit**: `ex_types`, `ex_type_set`, `ex_type_program` beside
  `ex_open_file`. The 4 KB buffer that cut a longer `tipi.txt` is gone.
- **Not yet** (voce 109): programs do not open addresses yet, Firefox does not offer itself as
  the default browser, and an installed application does not take its types by itself.
- **Tested** with `tools/prova_applicazioni.sh` at 32 and 64 bit, on a disk installed from the
  CD: the tab, a program chosen for `.bmp` written to `/boot/tipi.cfg` and gone after
  Predefinito, the group Indirizzi. From the CD the tab says that `/boot` cannot be written.

### VLC plays the video inside its window: child windows in ExWin (wserver 0.016, voce 105 step 5) — tested in QEMU

- **Before**, the video had a window of its own, next to VLC's: VLC 3 puts it inside its Qt
  interface only on X11, Windows, macOS and Wayland, and `embedded-video` was set to 0 by `sed`.
- **Child windows in ExWin** (`WIN_MSG_CREA_FIGLIA`, wserver 0.016): a zone of pixels inside a
  window, drawn over it and cut to its edges. It moves, hides and closes with the parent, takes
  no input, and `WIN_MSG_MOSTRA` hides it and shows it again with the same id. See
  [the desktop manual](scrivania.md#windows-inside-a-window-child-windows-wserver-0016).
- **Qt**: a native child widget is a child window, no longer a second top-level window. The
  `exwin` resource of `QPlatformNativeInterface` gives a widget's id. Corrected on the way: the
  flush of a child window used Qt's offset the wrong way round.
- **VLC** learns the ExWin window type (`tools/vlc-exos/applica.py`: `VOUT_WINDOW_TYPE_EXWIN`,
  the Qt platform `exwin`). `vout_exos` makes a child window of the video widget and VLC places
  the picture in it. The `sed` is gone. With `-I dummy` or `-I ncurses` the video keeps a
  window of its own.
- **The server waits for no client, not even for a new size**: `WIN_MSG_MISURATA` and
  `WIN_MSG_POSTA` waited up to ten seconds on a full mailbox. While VLC laid its window out the
  server stood still for minutes. Now they go without waiting and are said again at every turn.
- **Tested** with `tools/prova_figlie.sh` at 32 and 64 bit (a window with three children,
  photographed while it moves, grows and closes) and with `tools/vlc-exos/prova.sh`: the video
  moves in the middle of VLC's window, and the cone comes back when it ends.

### A command line up to 32 KB, at the console and over telnet (kernel 0.353, sh 0.014, kbd.drv) — tested in QEMU and on the test PC

- **Before**, a line typed over telnet or ssh stopped at 255 characters (the kernel's pty line,
  256 bytes) and at the console at 511 (sh, and one `kbd.drv` message). A pasted command, or a
  `gcc` line with many files, arrived cut.
- **The pty** starts with a 256-byte line and doubles it when needed up to `PTY_RIGA_MAX`
  (32,768, what a spawn carries); the input ring grows to take the whole line. A longer line is
  cut there and the session lives on.
- **sh 0.014**: one limit, `MAX_CMDLINE`, for the prompt, scripts and `-c`. The history (24
  lines) keeps every line at its own length in an arena that grows, not 24 copies of 512 bytes;
  if the line arrives in several pieces, the shell gathers them up to the newline.
- **kbd.drv**: at the console the line and the ring grow up to 32,768; a line longer than one
  IPC message arrives in several messages instead of being cut. The kernel's fallback keyboard
  (`tty.c`) has a fixed 32 KB.
- **Tested** with `tools/prova_riga_lunga.sh` at 32 and 64 bit, 13 out of 13: over telnet lines
  of 300, 4000, 20,000 and 32,000 characters, each writing a file compared byte for byte on the
  disk after power-off; one of 40,000 is cut, no file, and the session answers; at the console
  a line of 1200 typed key by key and recalled from the history. Also fine: termios, telnet
  (several sessions, end of session), ssh, nano, the shell test, VLC, locks and epoll.
- **On the test PC** (.253, 64 bit): updated with `netupdate -check -yes` from 0.352 and
  rebooted; `netupdate -verifica` all fine. Over telnet the lines of 300, 4000, 20,000 and
  32,000 characters arrive whole (306, 4006, 20,006 and 32,006 bytes in the files), the one of
  40,000 is cut and the session answers.

### netupdate 0.051 and 0.052: avvio and sistema are always looked at — tested in QEMU and on the test PC

With 0.050 an application with the same build as the installed one was not looked at any more,
and so neither were `avvio` and `sistema`, whose essential files (kernel, modules, libc) are checked
on the disk: a stale `ext4.mod` under a register that called it right stayed, and the disk came up
read-only. The `sempre` applications are never skipped. `tools/prova_modulo_disco.sh` 16 of 16;
`prova_menu_netupdate.sh` and `prova_verifiche.sh` publish the new menu and kernel in
`app/<id>.txt` and `app.txt` too, as `mknetinst.sh` does, not only in `elenco.txt`.

Looking at `avvio` every time, on the .253 each `-check` offered `boot/stage2.bin` "da verificare",
rewrote it with the boot sector and said "IL KERNEL E' CAMBIATO: riavvia". On the disk `stage2.bin`
never matches the list: `bootinstall` writes the sectors of `rdboot.lz4` in its `RDMAPPA` table,
and `svga.drv` the video mode after `SVGAMODE`. With 0.052 the file is the server's if, with the
table empty as published and one value of the mode byte, it has the server's hash. On the .253
(0.352, 64 bit) `netupdate -check` says "niente" and every check is fine.

### Kernel 0.352: at 64 bit the system calls run with interrupts on — tested in QEMU and on the test PC

At 64 bit `system -load` remounted the disk, printed "Riaccendo:" and stopped there: the machine
answered no more. The kernel spun forever in `ata_attesa_ms`, called by `sys_mount` for the empty
CD drive of `kernel.cfg`, with interrupts off: the clock did not move and the wait never ended. At
32 bit `int 0x80` is a trap gate (0xEF) and a system call leaves interrupts on
(`kernel/arch/x86/idt.c` says why); at 64 bit it had been an interrupt gate (0xEE) since the first
stage, and every system call ran with IF=0. Now it is a trap gate at 64 bit too
(`kernel/arch/x86_64/idt64.c`). `tools/prova_system.sh` at 64 bit: 8 of 8 (7 before). On the .253
(Q9650, 64 bit) `system -unload -yes` and `system -load` from the console: the disk is root again,
writable.

Also fixed, in the tests: `prova_sorgenti.sh` and `prova_pennello.sh` call scripts through
`sh`/`bash` (MEGA strips the execute bit); `libgit2-exos/prova.sh` takes headers and library from
the build, not the sysroot; the disk of `prova-fb64-nativo.sh` grows with the tools tree (a fixed
400 MB no longer held it); `prova_exbrowser_misura.sh` puts the pointer on the grip with `vai:`,
which checks it, and no longer says `[OK]` when the window did not move.

### exide compiles at 64 bit too (exide 0.027) — tested in QEMU and on the test PC

On 64-bit EX-OS a new exide project did not compile: "`/exos/start.S`: no such file or
directory" and "`exwin.h`: no such file or directory". The 64-bit tools CD
(`tools/mktools64.sh`) had neither the headers of ExWin and the other libraries nor `start.S` and
`libexos_avvio.a`; and even with them exide wrote `-m32` in its compile line.

- exide writes the line of its own architecture: `-m64` and 4 KB pages at 64 bit, `-m32` at 32.
- `mktools64.sh` copies the same files as the 32-bit CD, with the `ESOS_STUB` list read from the
  Makefile (one list only).
- `exhttp.h` includes `http.h`, which was on neither CD: it is in `ESOS_STUB` now.
- The 32-bit CD lacked the specs of `tools/gcc-exos/specs-condivise.sh`: its native `gcc` always
  linked `-static` ("attempted static link of dynamic object exwin.so"). Now it has them, with
  `ld-exos.so`, `libc.so`, `libgcc_s` and `libstdc++.so` in `/exos/lib`, as at 64 bit.

If an older project does not compile: in exide **Strumenti > Compilatore**, "Scrivi compila.sh",
and the new line replaces the one with `-m32`. `tools/prova_exide_compila.sh` (and `BIT=64`):
exide generates, the gcc inside EX-OS compiles, the window opens, at 32 and 64 bit. On the test
PC the project that did not compile now opens its window.

### VLC as on Linux: libvlc.so, libvlccore.so and every plugin a .so opened with dlopen (voce 105, step 4) — tested in QEMU and on the test PC

`/exos/bin/vlc` now runs on `/exos/lib/libvlc.so.5` and `libvlccore.so.9`, and each of its 241
modules is a `.so` in `/exos/lib/vlc/plugins/<kind>/`, opened with dlopen when VLC needs it, as on
Linux. Until now VLC was one program with every plugin linked in: three plugins with the same
name were lost (VLC names a module after its source file: flac, vc1, file), two tables had to be
made static by sed, and the FLAC packetizer was missing, so no FLAC played. The FLAC file of
`tools/vlc-exos/prova.sh` now plays at 32 and 64 bit like the rest.

- **libtool learns EX-OS** (`lib_libtool_exos` in `tools/librerie-exos/comune.sh`): in every
  per-system case of libtool's code in a configure, `exos*` goes where `linux*` is. Before it,
  libtool said "dynamic_linker=no" and built only static archives, for every autoconf port.
- **`gcc -shared` links the libc** as on Linux (`tools/gcc-exos/specs-condivise.sh`): `-lc` is
  `/lib/ld-exos.so`, so a library gets `DT_NEEDED ld-exos.so` and its libc symbols are checked
  when it is linked. Without it libtool's C++ links (`-nostdlib`, then the libraries g++ names)
  had no libc at all. A static program with `libc.a` that opens such a library skips that
  `DT_NEEDED` and lends its own libc, as before (`lib/libc_dl.c`).
- **libstdc++.la tells the truth** (`tools/librerie-exos/la-condivisa.sh`, called by
  `cxx-condivise.sh`): GCC's libtool had written "static only", and every C++ shared object
  linked on top of Qt took the non-PIC `libstdc++.a`.
- **ncurses is a shared library**: `libncurses.so.6`, `libpanel`, `libmenu`, `libform`,
  `libncurses++` (the `.a` stay for `-static` programs). VLC's text interface is a plugin, and a
  `.so` cannot carry the non-PIC archive. `tic`, `tput` and the others now use it.
- **`sincos`, `sincosf`, `sincosl`** declared in `<math.h>` (with `_GNU_SOURCE`): openlibm had
  them, the header did not; VLC's OpenGL output calls `sincosf`.
- **The modules' list** `plugins.dat` is written on the machine by
  `/exos/lib/vlc/vlc-cache-gen` (a cross build cannot run it): netupdate's check for VLC
  (`tools/netinst/verifiche/vlc.sh`) makes it when it is missing. Without it VLC still starts,
  but opens every module at each start.
- Only `glspectrum` is not built: EX-OS has EGL and GLES2, no libGL to link `-lGL` with (VLC's
  OpenGL output takes its functions through EGL and is there).

`tools/vlc-exos/prova.sh` at 32 and 64 bit: the three audio files compared with FFmpeg (FLAC
included), the ncurses interface and its volume, the three videos in their window, `vlc-cache-gen`
writes `plugins.dat`, the Qt interface with the cone: all `[OK]`. On the 64-bit test PC, updated
with netupdate: FLAC and MP3 on the real sound card, the ncurses interface over telnet, gizmo.mp4
and vp9cake.webm in their window, Qt with the cone; `plugins.dat` written by netupdate's check.
The ncurses `.so` files did not reach the tools CD (`tools/ncurses-exos/su-cd.sh` copied the
`.a` only): now they do.

### The archive by application: netupdate brings only what changed, ExPackage has Update and Upgrade (netupdate 0.050, expackage 0.002, voci 106 and 107) — tested in QEMU and on the test PC

- **The repository has a new archive next to the old one.** `app.txt` has one block per
  application: name, what it wants, **version** (the program's: VLC 3.0.24, nano 9.3) and
  **build**, the moment (UTC, `YYYYMMDDhhmm`) its files last changed; `app/<id>.txt` has its files
  with bytes and sha256. `versione.txt` carries the hash of `app.txt` (`app = ...`). The build
  moves by itself when the list moves (`tools/netinst/archivio_app.py`, run by `mknetinst.sh`): a
  rebuild with the same version — every port on ld-exos.so on 19/11 — arrives all the same.
- **The old `catalogo.txt` and `elenco.txt` hold only `[avvio]` and `[sistema]`.** A netupdate
  before 0.050 updates kernel and system (netupdate 0.050 is in it), and from the next round it
  reads `app.txt`. Kernel and system stay whole.
- **An application with the same build as the installed one is not looked at**: its list is not
  downloaded and its block in the register stays as it is. The others are compared file by file
  as before, and the register (`/boot/netupdate.reg`) records the version and build of each.
- **`-check`** updates only what is installed, and names the new dependencies that are missing;
  **`-check -yes`** does it without asking; **`-check -yesall`** installs those dependencies too.
  New applications come only with `-install:<app>`, with everything they want and their start
  menu entry if they are graphical (`grafica = si` in `app.txt`).
- **`netupdate -list`** the server's applications with their state (no, installato,
  **aggiornabile**) and version; **`-list:<piece>`** those whose name contains it; `-p` one page at
  a time, `-tab` for programs (five more columns at the end: version, build, updatable, installed
  version, graphical). `-install:list` stays as it was.
- **Files that do not arrive** are retried by themselves `tentativi` times (`/boot/netupdate.cnf`,
  3 if it does not say), then netupdate asks (with `-yes` it stops); those left go to
  `/boot/netupdate.err`, and the next `-check` names them first. The file goes when a `-check` ends
  with none missing. The `sistema.sh` check reports it.
- **ExPackage**: **Update** reads the list and the versions again, installing nothing;
  **Upgrade** updates the installed ones that are updatable (`netupdate -check -yes`), then
  removes the `[-]` and installs the `[+]` with the `[d]`. Next to the name, the repository's
  version; the state "aggiornabile".
- **Fault found (the 0.346 -> 0.351 jump):** between the update and the reboot the old kernel is
  still running, and it does not know `/lib/ld-exos.so`: `ls`, `sync` and every new program die
  with a page fault at 0. No harm done: `reboot` is inside the shell, and after the reboot all
  works. After "IL KERNEL E' CAMBIATO", just reboot.
- **Fault found: a VLC installed by netupdate did not start.** Qt 5 wants libpng16, FreeType and
  HarfBuzz, ported but never put on the CD or in the repository (the VLC tests copied them by
  hand), and zlib, pcre2, zstd its `vuole` did not name; the gcc of `base` wants libz and libzstd,
  nasm libz. Now there are `[libpng]` `[freetype]` `[harfbuzz]`, the right `vuole` (zlib and zstd
  no longer want `base`), and `mknetinst` checks with `tools/netinst/controlla_dipendenze.py`
  that every library asked for (`readelf -d`) comes with the chain of `vuole`. On a machine
  already updated: `netupdate -check -yesall`.
- **Fault found: toolinst (0.007)** kept 12 groups, 10 `solo`, 4 `file`, 8 `nota`, 4 `vuole` and
  read 16 KB of catalogue: the tools CD has 38 groups and 25 KB. Every list now grows with the
  file (`tools/prova_toolinst.sh`).
- **The first -check of 0.050 does not fetch again what is already right**: a file the register
  does not know but whose bytes and sha256 on the disk are the server's stays (on the test PC
  5141 files recognised, 2672 really changed).
- **Fault found: between the update and the reboot nobody could get in by telnet.** For every
  connection telnetd runs `/bin/telnetd` again, which was dynamic: with `/lib/ld-exos.so` already
  new and the old kernel it died at EIP 0 and the session closed without a byte (on the test PC
  and in QEMU). Now **telnetd, sshd and netupdate are static** like login, install and sh
  (`STATICI_OBBLIGATI` in the Makefile, `STATICI` in `tools/costruisci-utente64.sh`): a new
  session gets in, updates, and `reboot` (built into the shell) reboots. The other dynamic
  commands (`ps`, `ls`...) still die on the old kernel: just reboot.
- Tests: `tools/prova_netupdate_app.sh`, `tools/prova_expackage.sh` with Upgrade.

### Every program on /lib/ld-exos.so, the EX-OS libraries are real .so files (kernel 0.351, voce 105) — tested in QEMU

The rest of the third step of voce 105. Until now the shared libc served the ports; the system's
own programs still carried `libc.c` (at 64 bit) or went through `libc.so` and its bridges (at 32
bit), and the twelve EX-OS libraries were ET_EXEC files at fixed addresses with a table of names.
Now there is one way, the Unix one.

- **The kernel keeps one copy of each shared object** (`kernel/loader/condivise.c`,
  `SYS_SO_MAPPA` 274): code and read-only data are read once for the whole system and mapped in
  every process that loads the file, only the writable part is private. `ld-exos.so` and the
  libraries it loads (`DT_NEEDED`, `dlopen`) come from there. Measured with `tools/prova_ld.sh`
  (11/11 at 32 and 64 bit): six sleeping copies of a program cost 208 KB each at 32 bit (215 at
  64) against 219 (231) of the same program built `-static`.
- **Every command, every ExWin application, exilla and vlcapri are on `/lib/ld-exos.so`**, at 32
  and 64 bit. Static remain the drivers (they start before there is a filesystem to read a
  library from), `login`, `install`, `soccorso` and `sh` (the way in and the way to repair), and
  `extaskbar`, `wifid`, `hello`, `prova64`, `readlink`. `make verifica-statici` checks them by
  looking for PT_INTERP. At 64 bit every program carried the libc and ExWin inside: `pm` goes from
  451 KB to 78 KB, `/bin` from 5.7 MB to 2.8 MB, `/exwin/bin` from 10 MB to 1.2 MB, the ISO from
  39 MB to 28 MB.
- **The twelve libraries are ELF shared objects** (ET_DYN, `-fPIC`, no text relocations): exwin,
  exdlg, eximg, exfont, exhtml, excss, exjs, quickjs, exdom, exhttp, exsuono, exzip. What each
  offers is its version script, `lib/<name>/<name>.ver` (the same names as the old tables). A
  program names the ones it cannot live without (`exwin.so`, `exdlg.so`, `exhttp.so`,
  `exhtml.so`, `exdom.so`, `exzip.so`) and the interpreter loads them; the optional ones (`excss`,
  `exsuono`, the two JavaScript engines) keep a small stub that opens them with `dlopen` and lives
  without them. `exlib_apri()` and `exlib_simbolo()` are still there, on top of
  `dlopen`/`dlsym`.
- **Gone:** `libc.so` and its bridges (`lib/libc_ponti.c`, `tools/genlibc.py`), the loader
  `lib/exlib/exlib.c`, the fixed library addresses between 0x04000000 and 0x08000000
  (`lib/*/*.ld`, `tools/fette.py`) and the kernel's old library loader (`kernel/loader/lib.c`):
  `SYS_LIB_APRI` (248) and `SYS_LIB_TROVA` (238) now return ENOSYS.
- **The floppy too:** `ld-exos.so` is in `/rdboot/lib`, and the kernel looks for an interpreter
  in `/lib/...` also under `/rdboot` and `/cdrom`, so a program on the floppy or on the CD starts
  before anything is mounted on `/lib`.
- **The address of a function is the same everywhere.** In a program built without `-fPIC` the
  address of `strlen` is its PLT entry: `dlsym(RTLD_DEFAULT, "strlen")` gave the libc's and
  `&strlen` the program's. Now, as in glibc, an undefined FUNC symbol with a value in the
  program is the definition for every lookup except the JUMP_SLOT that fills that PLT entry.
- **The stage 2 bounce buffer moved** (`RDSEG` 0x90000): it read the base system at 0x80000, on
  top of the tail of a kernel larger than 448 KB, and the 64-bit kernel 0.351 (461,008 bytes)
  died after "J" without a line on the serial port. The kernel can now be 512 KB, and the
  Makefile refuses a larger one.
- **exide 0.026** writes the link line of a program on `ld-exos.so` with the `.so` files of
  `/exwin/lib` (or `/cdrom/exwin/lib`); the tools CD carries `libexos_avvio.a` and the public
  headers, and only the stubs of the optional libraries.
- ! A program built before 0.351 against `libc.so` or a library stub does not start any more:
  rebuild it, or take it again with `netupdate`.

### The shared libc: /lib/ld-exos.so, and the kernel starts the interpreter (kernel 0.350, voce 105) — tested in QEMU

The third step of voce 105. Until now every program carried the libc inside it (`libc.a`), and a
program linked to shared objects loaded them itself at start. Now there is a shared libc, as on
every Unix, and a program linked without `-static` uses it.

- **The kernel honours PT_INTERP** (0.350). A program that names an interpreter gets it mapped
  after its own image (an ET_DYN, read once into the process), an auxv at the top of the stack
  (`AT_PHDR`, `AT_PHENT`, `AT_PHNUM`, `AT_PAGESZ`, `AT_BASE`, `AT_ENTRY`) whose address goes in the
  first of the four words the program starts from (0 before, and still 0 for a static program),
  and starts there. Until 0.349 PT_INTERP was ignored.
- **/lib/ld-exos.so is the libc and its own interpreter**, as musl does it (`lib/libc_ld.c`): it
  relocates itself, loads the program's `DT_NEEDED` with the same loader as `dlopen`
  (`lib/libc_dl.c`), relocates the program (COPY relocations too), binds its own variables to the
  program's copies (`environ`, `optarg`, `stdout`...), runs its constructors and the libraries',
  and jumps to the program. The program keeps its own start (`libexos_avvio.a`: `_libc_start`,
  its constructors, `main`); in the sysroot `libc.so` is a linker script that joins the two.
  `-static` still takes `libc.a`.
- **The order of the global scope is Linux's:** the libc enters where a `DT_NEEDED` names it, so a
  library before it wins (VLC's `libvlc` defines `putenv`, `setlocale`... for its plugins).
- **`dlsym(RTLD_NEXT)` is real:** the first definition after the caller's module. Until now it
  was the global scope, and a library that wraps a libc function found itself again.
- **VLC uses its `bin/override.c` as it is**: with `libc.a` inside, its `putenv`, `setlocale`,
  `strerror`... were a second definition of the libc's names and the file was replaced by an empty
  one; now the program's win, and reach the libc's with `dlsym(RTLD_NEXT)`. `tools/vlc-exos/prova.sh`
  as before at 32 and 64 bit (the FLAC file waits for step 4, VLC's plugins as `.so`).
- A program built before, with `libc.a` inside and its own `.so`, also has PT_INTERP but does not
  name `ld-exos.so`: the interpreter lets it start as before. ! With kernel 0.350
  `/lib/ld-exos.so` must be there: kernel and libc go together.
- Built by `tools/costruisci-ld.sh` (the two sysroots, `/lib` of both CDs, the libc of today of
  the third-party builds). Tests: `tools/prova_ld.sh` 10/10 at 32 and 64 bit; `tools/prova-dl/`
  (start, dlopen, 40 libraries with TLS and threads, C++ with exceptions, QuickJS) passes with
  the libc inside and with the shared one (`LIBC_CONDIVISA=1` for `prova-tante.sh`).
- **The ports are on it**: bzip2, xz, lz4, zstd, PCRE2, Expat, OpenSSL, ncurses, FFmpeg,
  MariaDB, httpd, PHP, Valkey, Mesa, nano and VLC are built without `-static`, every program
  with PT_INTERP `/lib/ld-exos.so` and the shared libraries it names. The tests of each pass at
  32 and 64 bit (nano, Valkey, EGL, OpenSSL, httpd with PHP, MariaDB with the four connectors,
  the MariaDB service on a disk installed from the CD, the compressors, VLC). `[mariadb]` now
  wants `bzip2`, `xz`, `lz4` and `pcre2` too: `mariadbd` names them. ! A test that copies the
  libraries a program names skips `ld-exos.so`: it is the system's, in `/lib` of the CD.

### pthread_cancel stops a thread that waits, FD_CLOEXEC closes at exec, posix_spawn (kernel 0.349, ip.drv 0.027, voce 105) — tested in QEMU

The first step of voce 105: what VLC's generic POSIX code needs from EX-OS, implemented instead
of worked around (until now VLC was built on its Android thread subset and its own `netconf.c`).

- **pthread_cancel cuts a wait short.** Until 0.348 a thread asleep in `read` or `poll` was
  cancelled only when the data came: the request did not reach a wait in the kernel. Now the
  libc marks the POSIX cancellation points (`read`, `write`, `poll`, `select`, `epoll_wait`,
  `recv`, `send`, `accept`, `connect`, `nanosleep`, `sleep`, `usleep`, `clock_nanosleep`,
  `sem_wait`, `sem_timedwait`, `waitpid`, `sigwait`, `sigsuspend`, `pause`, `fcntl(F_SETLKW)`)
  with a bit in the syscall number (`SYS_PUNTO`); the kernel ends that wait with EINTR as a
  caught signal does, or answers EINTR at once when the request is already there (POSIX: a
  `read` with data ready still acts), and the libc ends the thread with its cleanup handlers.
  With cancellation disabled nothing changes. A kernel before 0.349 answers ENOSYS to the bit,
  asked once: cancellation as it was.
- **accept and connect can be interrupted** (ip.drv 0.027): `IP_MSG_RITIRA` answered only a
  pending `poll` or `epoll_wait`; now also a pending accept (-EINTR, also when queued behind
  another process's accept) and connect (-EINTR, the half-open connection is dropped). So a
  signal cuts them short too, as on Linux (accept restarts with `SA_RESTART`, connect never).
- **FD_CLOEXEC is real.** `fcntl(F_GETFD)` answered 0 and exec kept every descriptor, so after
  `fork` + `exec` the child held the parent's pipes and their reader never saw the end. Now the
  bit is kept (`open(O_CLOEXEC)`, `pipe2(O_CLOEXEC)`, `F_SETFD`, `F_DUPFD_CLOEXEC`, the new
  `dup3`; `dup`, `dup2` and `F_DUPFD` clear it), and exec closes those descriptors and gives back
  the numbers of the libc's own (sockets, epoll, shm), whose state stayed in the old program.
- **posix_spawn and `<spawn.h>`:** fork, the file actions in the child in the order given (open,
  close, dup2, `addchdir_np`; a list that grows), the attributes (signal mask and defaults,
  `SETSID`, `SETPGROUP` for its own group, `RESETIDS`; one scheduling policy, `SCHED_OTHER` at
  priority 0), execve, or the `PATH` search for `posix_spawnp`. The exec error comes back
  through a pipe with O_CLOEXEC: `posix_spawn("/no/such")` is ENOENT and no child is left.
- **clock_nanosleep** (relative, and `TIMER_ABSTIME` on its own clock; ENOTSUP on a CPU clock)
  and **strerror_l** (one language of messages: strerror's).
- Found on the way: the syscall number in the frame kept the bit, and `ipc_recv_tmo`, which picks
  by that number the wait a signal cuts, took the one nothing cuts.

`tools/prova_annulla.sh` (`tools/prove/annullaprova.c`): a thread cancelled 300 ms into each of
those waits ends at once with `PTHREAD_CANCELED` and its cleanup run (nanosleep in 90 ms: the
kernel's sleep looks every 100 ms, as for `kill`), cancellation disabled leaves the `read` alone, a request
already there ends a `read` with data ready, `FD_CLOEXEC` through `fork` + `exec`, `posix_spawn`
with `adddup2` of a pipe read to its end, `clock_nanosleep` and `strerror_l`: 21 of 21 at 32 and
64 bit. `prova_eintr.sh`, `prova_segnali.sh`, `prova_epoll.sh` and `prova_moltifili.sh` still
pass.

**VLC is back on its own POSIX code:** `src/posix/thread.c` (real `pthread_cancel`, `mwait` on
`clock_nanosleep`, conditions on the monotonic clock), `error.c` (`strerror_l`) and `netconf.c`
(`posix_spawnp`), as they come in the archive. Gone from `tools/vlc-exos`: the Android thread
subset, `indirizzi.c` (futex stand-ins) and a `netconf.c` of its own; `<unistd.h>` now says
`_POSIX_CLOCK_SELECTION` and `_POSIX_SPAWN`. `tools/vlc-exos/prova.sh` as before at 32 and 64
bit, but for `sin-441-1s-44100.flac`, `[NO]` until the plugins are `.so` files: in the one-program
VLC the FLAC decoder and packetizer have the same entry name and the linker keeps one (the symbol
rename that hid it is gone: voce 105 wants the cause fixed). Next: the shared libc, in a clone of
the repository.

### Qt 5 on EX-OS, and VLC with its menus (tools/qt5-exos, kernel 0.348, voce 85) — tested in QEMU

VLC's window had no menu and no controls: in VLC 3 those are the Qt interface, and Qt was not
on EX-OS. Now it is, built the same way as Apache, PHP and MariaDB: a script, the newest sources,
a group on the tools CD, a check for netupdate, the tests at 32 and 64 bit.
- **Qt 5.15.19** (qtbase and qtsvg, the last public Qt 5), `tools/qt5-exos/costruisci.sh [32|64]`:
  Core, Gui, Widgets, Network with SSL (the OpenSSL 4.1 of the sysroot), Sql with SQLite, Xml,
  Svg, PrintSupport, Concurrent, Test, all shared, in `/exos/qt5`. The fonts are DejaVu 2.37 in
  `/exos/qt5/lib/fonts` (there is no fontconfig). The sources go in `tools/sorgenti-terzi.txt`;
  Qt signs nothing, so `aggiorna-sorgenti.sh` takes its published `.sha256` for these two only.
- **The platform plugin "exwin"** (`tools/qt5-exos/qpa-exwin`): every Qt window is an ExWin
  window, painted through the server's shared zone; keyboard, mouse, wheel, right button, close
  box, menus and tooltips (popup windows of the server). The mkspec is `exos-g++`.
- **What it took in the libc** (in the sysroots with the new
  `tools/librerie-exos/aggiorna-sysroot.sh`): `nfds_t`, `<byteswap.h>`, `O_LARGEFILE`,
  `_SC_SYMLOOP_MAX`, `statvfs64`, `CLD_*`, `waitid()` with `WEXITED`/`WNOWAIT`, `<resolv.h>`
  (`res_init`), `struct ifreq`/`ifconf` and the `SIOCGIF*` numbers (the interface list is empty
  until interfaces have names, voce 101), the IPv6 socket options and `struct ipv6_mreq`.
- **Kernel 0.348:** `waitpid` with `WNOWAIT` leaves the zombie (for `waitid`), and **a thread can
  read the console**: the foreground check compared the thread's own pid, so every thread but
  the first got "end of input" and the keys went to the shell. VLC's text interface reads the
  keyboard from a thread: `q` did not quit it. `tools/prova_curses.sh` now tests it
  (`tools/prove/cursesfilo.c`).
- **Every port rebuilt** on the new libc: `tools/librerie-exos/ricostruisci-tutto.sh` (new) does
  every `tools/<name>-exos/costruisci.sh` in order at 32 and 64 bit; Qt goes before VLC.
- **VLC:** `vlc -I qt film.mp4` opens VLC's window with its menus, the time bar, the buttons and
  the volume; the video stays in its own window (`embedded-video` off: VLC 3 puts it inside the
  interface only on X11, Windows and macOS). `vlc -I ncurses` is the text interface. The `[vlc]`
  group now wants `[qt5]`; VLC finds Qt through its RUNPATH `/exos/qt5/lib`.
- **Not yet in Qt:** QSharedMemory and QSystemSemaphore (no named semaphores or IPC between
  processes), QDnsLookup, QNetworkInterface (empty), file times (`futimens`), inotify. moc, rcc
  and uic run on the build machine only.
- **At 32 bit Qt is built with `-no-sse2`:** Qt 5 turns SSE2 on in all its libraries on its own
  and refuses to start without it; EX-OS at 32 bit runs on a Pentium MMX.
- **Tested in QEMU at 32 and 64 bit:** `tools/qt5-exos/prova.sh` 9/9 (`ciaoqt`: the window,
  typing in a line edit, a button, the File menu and its Esci, a property animation, a PNG
  written and read back, no FAULT); `tools/vlc-exos/prova.sh` with `vlc -I qt` (VLC's log says
  the "qt" interface is in use, its window on the screen) and `vlc -I ncurses` (the screen read
  back, `q` quits), the audio and the three videos as before; `tools/prova_curses.sh`,
  `tools/prova_tetti.sh`, `tools/prova_segnali.sh` and `tools/prova_telnet_piu.sh` for kernel
  0.348.
- **The middle of VLC's window was black, without the cone** (19 November): the plugin's
  `winId()` was the server's window id, which exists only from `setVisible`; Qt reads `winId()`
  once, when the window is made, and kept 0. With 0 a child widget that repaints alone (the cone
  fades in) finds no native parent, and Qt threw its flush away: painted, never on the screen.
  Now `winId()` is never 0. Found with `QT_EXWIN_DEBUG=1` (the plugin says what it paints and
  flushes) and `QT_LOGGING_RULES=qt.widgets.painting=true`, both passed by the two tests;
  `ciaoqt` checks `nativeParentWidget()` (QT-NATIVO) and the VLC test counts the cone's orange.
- `VLC_SOLO_COLLEGA=1 tools/vlc-exos/costruisci.sh` really only relinks now (9 s): `lib_per`
  emptied the build tree first, so it was a whole build from fresh sources (`LIB_TIENI=1` in
  `tools/librerie-exos/comune.sh`).
- **VLC's volume read 0% and did nothing** (19 November): `aout_exos` had no `volume_set`, so
  VLC had no volume at all (the Qt slider at 0%, `----` or 0% in ncurses). Now it is VLC's own
  software volume, as with ALSA (`modules/audio_output/volume.h`): the slider, `a`/`z` in
  ncurses and `--aout_exos-gain` (0..8) change the samples, VLC remembers the level for the next
  start, and the card's master volume (`audio -v`, the Volume panel) stays the user's. Measured on
  what the card plays, a 1 kHz tone at 10000: 1250 with `--aout_exos-gain=0.125`, 7303 after two
  `z` (90%, i.e. 0.9 cubed). The VLC test now plays that tone in ncurses and checks the WAV.
- **The end of every sound was cut, and a short one was never heard** (19 November): at the end
  `aout_exos` waited until the driver had *taken* every sample, then closed; but what the driver
  takes sits in the card's two halves, not heard yet, and closing stops the DMA on it. Every file
  lost its last tenth of a second, and a sound shorter than the two halves (all taken at the
  start) none at all. Now the drain also waits for two underflows of the ring (`sottoflussi`,
  one per interrupt with nothing left to take): both halves have played. `small-shot.mp3`: 0.21 s
  of 0.31 before, the whole of it now.
- **The VLC test now listens to each audio file alone:** QEMU's `wavcapture` records the card
  around each one, and the recording is compared with what FFmpeg on this machine decodes from
  the file: as long, as many seconds of sound, the same peak. The old check counted the seconds
  of sound of the whole run, so it passed even with a file that never reached the card.
  `sound.ogg` turned out to be silence (-91 dB: it still tests the Vorbis decoder, and the check
  wants silence back), and `small-shot.flac` is not decoded by VLC 3.0.24 even on Linux
  (`cvlc --aout afile` writes an empty WAV; FFmpeg decodes it): the test uses Firefox's
  `sin-441-1s-44100.flac` instead.

### GNU nano 9.3 (tools/nano-exos) — tested in QEMU

The text editor of every Linux, at 32 and 64 bit, on the ncurses of tools/ncurses-exos:
`/exos/bin/nano`, the system nanorc in `/exos/nano/nanorc` with the syntax colouring of
`/exos/nano/share/nano` (C, sh, Python, HTML, Makefile...). Group `[nano]` of the tools CD,
`netupdate -install:nano`, and a check for netupdate (`tools/netinst/verifiche/nano.sh`).
- **Sources:** nano 9.3 from ftp.gnu.org, signed by Benno Schulenberg (key
  `168E6F4297BFD7A79AFD4496514BBE2EB8E1961F`, from the GNU keyring), in
  `tools/sorgenti-terzi.txt`: `tools/aggiorna-sorgenti.sh -scarica nano` takes the newest.
- **No UTF-8:** libncurses is the byte library, the libc has no UTF-8 locale, the console is
  CP437 (voce 30).
- **What the libc lacked, now there (18 November):** `<stdio_ext.h>` (`__fseterr`, `__fpending`,
  `__freading`, `__fpurge`... as musl: gnulib's fseterr.c is an `#error` without them);
  `st_atim`, `st_mtim`, `st_ctim` in `struct stat` (POSIX 2008; the seconds of `st_mtime`,
  `tv_nsec` 0); `pathconf`/`fpathconf` with `_PC_PIPE_BUF`, `_PC_MAX_CANON`, `_PC_MAX_INPUT`,
  `_PC_VDISABLE`, and `fpathconf` on a pipe (it answered EBADF: a pipe has no size).
- **struct stat grew again, without breaking anything:** as for `st_rdev` on 7 November, stat,
  lstat, fstat and their `*64` get a third symbol (`__exos_stat3`, `__exos_stat64_3`...) for new
  code; `__exos_stat2` and the old names stay and fill only the struct they knew (the user's
  choice).
- nano is linked to the libc of today (`libc_di_oggi` in its script), not to the older one of
  the sysroots.
- **Tested:** `tools/nano-exos/prova.sh` 6/6 at 32 and 64 bit: `nano -V`, the title bar and
  the help lines read back from the screen, a line typed and saved with ^O, `cat` reads it,
  the system nanorc with the syntax files opens a `.c`, no FAULT.

### The fixed ceilings that were left go (kernel 0.347, voce 35) — tested in QEMU

Fixed numbers in the code, against the rule that a ceiling comes from the configuration or
the hardware. They all grow now, as the process and file tables have done since 0.282:
- **spawn and exec:** up to 0.346 at most 512 arguments and 32 KB of strings, and **the
  environment variables after the 32nd were dropped without a word** (a make or a mach has
  more). Now the kernel measures what the caller passes and allocates exactly that; the
  ceiling is the kernel heap (and 1 GB for one command line);
- **disks:** 16 block devices in all, 16 partitions per disk, 8 disks served by a process
  (USB sticks): now as many as there are. `disk` still shows 16 per disk (the `DiskInfo`
  ABI) and says when there are more;
- **kernel.cfg:** read in 8 KB (beyond, the last sections were lost), 16 `[modules]`, 32
  `[env]`: now the whole file and every line;
- **the floppy:** 64 open files; **shm_open:** 1024 zones per process (libc);
- **`dup()` and `fcntl(F_DUPFD)` of a socket** answered EOPNOTSUPP: now they work, the
  socket closes with its last descriptor and a fork hands it to the child once. `dup2` of a
  socket is still EOPNOTSUPP;
- the environment table in every process control block (32 × 128 bytes) was never used:
  gone, 4 KB less per process in the kernel band.
- **Tested:** new `tools/prova_tetti.sh` (3000 arguments and 200 variables through
  `spawn_ex` and `fork`+`execve`, 1500 shm zones, socket `dup` across a fork, a disk with 22
  logical partitions where the last one mounts and reads) and `tools/prova_tetti_cfg.sh` (a
  13.6 KB kernel.cfg with 20 more modules and 40 more variables, installed on disk), 32 and
  64 bit.
- **Still there:** an ELF with more than 4 segments is loaded whole instead of on demand
  (slower, correct); `gfedit` keeps 512 lines and 200 columns (it refuses to save a file it
  could not open whole); at most 4 redirections per spawn (`SPAWN_MAX_AZIONI`, an ABI); the
  128 KB kernel stacks in the first 64 MB (about 450 tasks, a decision to take with the user).

### A signal cuts a wait on a socket short (kernel 0.346, ip.drv 0.026, voce 37) — tested in QEMU and on the bench PC

- **poll, epoll_wait, recv and send on a socket return EINTR** when a caught signal arrives,
  as on Linux: recv and send start again after a handler with SA_RESTART, poll and
  epoll_wait never do. Until 0.345 a thread in poll on a socket did not wake with
  `pthread_kill`: Apache and MariaDB worked around it by looking every 100 ms.
- **How:** the wait is in ip.drv, so cutting it in the libc alone would leave ip.drv's late
  answer in the mailbox for the next call. The kernel has an IPC wait a caught signal ends
  (SYS_IPC_RECV_SEG 272, and _SEG_R 273 that SA_RESTART restarts); then the libc sends
  IP_MSG_RITIRA and ip.drv answers the pending wait at once — exactly one answer, so
  nothing stale is left. A new libc on an older kernel or ip.drv falls back to the old
  wait.
- **Tested:** new `tools/prova_eintr.sh` (`tools/prove/eintrprova.c`, against a libc.a made
  from today's sources), 32 and 64 bit: poll, poll with SA_RESTART, epoll_wait, the next
  poll finds the client at once, recv with SO_RCVTIMEO cut and restarted, `pthread_kill` on
  a thread in poll, a poll without signals waits its timeout: 8/8.
- **On the bench PC (.253, 64 bit, 18/11):** 0.346 and ip.drv 0.026 through netupdate,
  sha256 of the kernel checked before the reboot, `netupdate -verifica` all fine; the same
  test on the machine: 8/8.
- **Not yet:** a blocking recv or accept with no timeout still cannot be cut (its request
  stays in ip.drv until data comes); the toolchain's libc.a (sysroot) is not redone, so the
  programs built with it (Apache, MariaDB, Valkey) get this when they are linked again.

### The bench PC's switch-off: what its BIOS does first (voce 102, under way)

- `shutdown` does not switch the .253 off. Its ACPI tables, read with `sonda.drv -acpi` and
  disassembled with iasl, show that the BIOS's `_PTS(5)` sets two bits of the nForce chipset
  (ports 0x4401 and 0x4405, bit 7) that EX-OS does not touch; on the machine the second one
  is off. Whether that is the cause is tried with the user at the machine.
- `sonda.drv` 0.011: `-porta:IND` reads an I/O port, `-porta:IND|=VAL` sets bits in it.

### Every driver has -install and -remove (voce 24) — tested in QEMU

- **Each driver writes its start in the right place** (the user's choice of 17/11): USB
  (ehci, ohci, uhci, xhci), cardbus, sis, ar5k, mouseser `[com1|com2]` write a block in
  `/boot/avvio.sh`, headed `# -install <driver>`, that hwconfig carries over; the network
  cards (e1000, ne2k, pcnet, rtl8169, sis900, nforce) put their line right before
  `ip.drv &` in the network chain, or write the whole chain (card, ip.drv, dhcp) when there
  is none; the sound cards (ac97, es1371, hdaudio, sb) write `audio = /dev/<driver>` in
  `[modules]` of `/boot/kernel.cfg`, as `audio -i` but without the test, only if the probe
  finds the card, and `-remove` takes only their own value.
- **A line hwconfig already wrote counts**: `-install` says "gia' in /boot/avvio.sh (riga
  N)" instead of starting the driver twice, `-remove` comments it out.
- **The parts of the system say who starts them**: pci, ip, kbd, svga; the test tools
  (ramdisk, mappa, fetta, sonda, vgaprova, wifisim) are started by hand.
- The code is in libc (`driver_installa`, `driver_installa_rete`, `driver_installa_modulo`,
  `driver_chi_accende`, `file_sostituisci`): every file is written through `.nuovo` and a
  rename. 28 drivers moved +0.001.
- **Tested:** new `tools/prova_install.sh`, 32 and 64 bit: a disk installed from the CD, the
  missing drivers added with debugfs, an Intel HDA: 40/40.
- **Not yet:** several network cards together — every driver registers as "rete0" and
  ip.drv has one link (voce 101, the user's request: one driver per card, all cards of a
  model served).

### A telnet session takes away what it started (telnetd 0.016, voci 21 and 100) — tested in QEMU and on the bench PC

- **At the end of a session telnetd stops the whole tree, not only the shell**, as SIGHUP
  does on Unix (the user's choice of 2/11). A `dmesg -segui` or a job started with `&` used
  to stay asleep for ever on a pty with nobody on the other side. EX-OS has no process
  groups: telnetd reads pid and parent of every process (`proc_uso`, as `ps`) before it
  stops the shell, stops every descendant, and repeats while it finds new ones. The console
  says "telnetd: chiusi N processi lanciati dalla sessione".
- **Jobs started with `&` from the session go too**: that is the price, and it was chosen.
- **Tested:** `tools/prova_telnet_piu.sh` (32 and 64 bit) now starts `dmesg -segui &` and
  `sh -c 'dmesg -segui' &` in a session, cuts the connection and checks from another
  session that ps has no dmesg left: 8/8. `tools/prova_telnet.sh`: all fine at 32 and 64 bit.
- **Measured, still open:** with those jobs running the session is seen closed after about
  22 s, not the 2-4 s of an idle session: the loop does not count as idle (voce 100).
- **On the bench PC (.253, 64 bit, 17/11):** telnetd 0.016 through netupdate; the same test
  against the machine: 8/8, the session's dmesg gone after 22 s there too.

### ATA: a failed FLUSH CACHE is tried again, BSY and DMA wait 30 s (kernel 0.345, voci 40 and 70) — tested in QEMU and on the bench PC

- **FLUSH CACHE tried once more after a reset, as Linux's libata does.** A flush that ran
  out of time was an EIO at the first go, and a mount that flushes (ext3/ext4 journal) put
  the volume read-only. Now dmesg says "FLUSH CACHE fallito ... ci riprovo una volta", the
  IDE channel is reset and the flush is sent again; AHCI already restarts the port.
- **BSY and DMA wait 30 s** (were 5 and 8), the user's choice of 2/11; the BSY waits of a
  PIO transfer and of a channel reset give the processor away meanwhile.
- **"timeout BSY" says who and how long:** the ms really waited, the calling function
  (addr2line on kernel-intero.elf), the pid and the holder of the disk lock.
- **What it found (voce 70):** Firefox's "Profile Missing" in QEMU was FLUSH CACHE at mount
  waiting for the host to write a fresh 1.1 GB disk image: 60 s measured. The Exilla tests
  now `sync` the image before QEMU; `SENZA_SYNC=1 tools/exilla/prova-riapertura.sh` keeps
  the slow flush on purpose: at 32 and 64 bit the first flush times out, the second one
  succeeds and the volume is mounted read/write.
- **tools/exilla/prova-riapertura.sh rewritten:** it took a Firefox linked before 0.339 and
  tested nothing. Now it packages the current one on a fresh ext4 disk and checks the page
  at both starts, Ctrl+Q (exit code 0) and prefs.js. In QEMU Firefox starts again after
  Ctrl+Q at 32 and 64 bit; the laptop's report of 1/11 is still to be tried on the laptop.
- extfs, ext4, smonta, montaggi and cachedisco regressions pass at 32 bit; extfs and ext4
  at 64 bit too.
- **Bench PC (17/11):** updated with netupdate, kernel sha256 517448e1... checked before the
  reboot; 0.345 starts, root ext4 read/write, no BSY timeout or flush error in dmesg, page
  cache still 1024 MB, `netupdate -verifica` all fine.

### `cachedisco` in kernel.cfg counts (kernel 0.344, voce 27) — tested in QEMU and on the bench PC

- **Up to 0.343 `cachedisco` was never read.** The page cache was made at the first disk
  read, at PASSO 13a, and kernel.cfg is read at 13b: on the bench PC `cachedisco = 1024`
  still gave 383 MB. Now the cache is made after kernel.cfg (`blk_cache_pagine_avvia`, or
  the first disk read if it comes later).
- **Why it matters (measured on the bench PC, 17/11, kernel 0.343):** Exilla starts in
  59.8 s cold, 4.0 s warm; after 587 MB of other files are read, 32.3 s and 211 MB read
  again: 383 MB of cache does not keep Firefox. With 0.344 and `cachedisco = 1024` on the
  same PC: 32.0 s cold, 3.7 s warm, and **1.2 s after the same 587 MB** (23 MB read). The
  first 59.8 s was the first start after an Exilla update (390 flushes); the true cold start
  is about 32 s either way, and that is what is left to do (scattered 4 KB faults, PIO).
- **383 MB is 1/8 of the RAM the kernel counts under 4 GB** (3071 MB on a 4 GB machine), not
  the 4 MB table: that one allows 512 MB at 64 bit, 682 at 32. The table lives in the 64 MB
  kernel band; the default and where the table goes are for the user to decide.
- `bootinst` names the file it maps (`kernel.new` too) in its errors (voce 60).
- `tools/prova_cachedisco.sh`: the CD as it is (63 MB, made after kernel.cfg, the second read
  of a 4 MB file from the cache), `cachedisco = 48`, `cachedisco = 0`, and at 64 bit 4 GB with
  `cachedisco = 1024`: 1024 MB. 5 out of 5 at 32 bit, 6 out of 6 at 64.

### netupdate tries a failed boot map again (netupdate 0.049, voci 60, 49, 47) — tested in QEMU

- **A map that failed is written down** in `/boot/netupdate.avvio`. The next `netupdate
  -check` rewrites it first, even with nothing to update, and while the file is there it
  keeps `rdboot.lz4.old`, the sectors the old map still points to. Up to 0.048 the message
  said "rilancia netupdate", and the next run did not rewrite the map. `netupdate -avvio`
  does the same by hand. `tools/prova_verifiche.sh` phase E: 19 out of 19 at 32 and 64 bit.
- **The system check (`sistema.sh`) also looks for ExPackage**: `/exwin/bin/expackage`, and
  its line in the start menu (a suggestion with the line to add). Tried on the bench PC with
  a menu without the line.
- **The parts a build leaves out are said in one way**: `tools/mancanti.sh` writes "MANCA
  name | command" (OpenSSL, libgit2, FreeBASIC, rustc, the third-party libraries, ncurses,
  Exilla, the CJK fonts), and the publishing script asks, on a terminal, which ones to build,
  builds them and composes the repository again.

### Exilla: the first tab's address bar works from the second start on (voce 73) — tested in QEMU, package to be published

From the second start of Firefox without an address, what was typed in the
first tab's bar never opened; in a new tab it did. The cause is in
`Tabbrowser.sys.mjs`, line 752. While the start page is still a
session-restore promise, Firefox makes the first `<browser>` remote, in the
"privilegedabout" process. EX-OS launches no child processes, so that
browser never loads anything, and on Enter the console says
`aBrowser.frameLoader.remoteTab is null`. Now the remote type is chosen
only when the window has content processes (`gMultiProcessBrowser`);
without them the browser stays in the main process, like those of new tabs.
The patch is `tools/exilla/patch/browser_components_tabbrowser_Tabbrowser.sys.mjs.patch`.

Tested with `tools/exilla/prova-primotab.sh` at 32 and 64 bit: two starts
on the same profile, the address typed in the first tab and in a new tab,
a photo after Enter. 8 of 8 at 32 and at 64 bit; before the fix the second
start gave `remoteTab is null`. The first tab starts blank, like new tabs.

On the bench PC, with the new package installed, the fault stayed: the
profile keeps the JavaScript already compiled (`startupCache`), and Firefox
drops it only when the build number inside the `firefox` program changes,
not when `omni.ja` does. exilla 0.007 remembers size and date of `firefox`
and of the two `omni.ja` in `~/.exilla/installata` and, when they changed,
starts Firefox once with `MOZ_PURGE_CACHES=1`: one slower start after each
update, not at every start. Tested with `tools/exilla/prova-aggiornamento.sh`:
a profile used with the previous `omni.ja`, then updated; without exilla the
first tab stays dead, with exilla it loads, and at the next start the cache
stays. 14 of 14 at 64 bit and at 32 bit.

### telnetd serves several sessions at once (telnetd 0.015, voce 62) — tested in QEMU and on the bench PC

Up to 0.014 telnetd served one session at a time: a second connection was
accepted and stayed mute until the first one exited, and a forgotten
session locked everyone else out. Now each accepted connection goes to a
copy of the program (`telnetd -sessione N`), which serves it as before,
while the parent goes straight back to accepting. The connection is handed
to the copy with `IP_MSG_EREDITA` (ip.drv 0.021). A copy rather than
`fork()`, because fork lives only in the static libc and telnetd uses
libc.so; ExWin does the same. No ceiling: each session costs a process, a
pty and a shell. The status bar shows how many there are (`TELNET cnn 2`).
With an ip.drv older than 0.021, telnetd says so and falls back to one
session at a time.
On the bench PC (17/11): `tools/telnet_piu_prova.py` 6 out of 6, first on
a copy listening on port 2341 and then on the telnetd of the boot, port 23,
under kernel 0.343; `dmesg -segui` held open while two other sessions
answer. Seen there and older than 0.015 (voce 100): when a session closes,
a `dmesg -segui` started from its shell stays alive.

Tested with `tools/prova_telnet_piu.sh` at 32 and 64 bit: three sessions
open together each answer their own command, one closes, a fourth comes in
and the two left still answer (6 of 6). `prova_telnet.sh` and
`prova_telnet_fine.sh` pass at 32 and 64 bit.

### No ceiling on mounted volumes (kernel 0.343, mount 0.005, automount 0.005, voce 50) — tested in QEMU, runs on the bench PC

- **The mount tables grow**: they were 6 mount points in all (VFS), 4 ext volumes, 4 FAT, 2 ISO
  9660 and 5 lines in the `[mount]` section of `kernel.cfg`, all `#define`s against the rule
  "no fixed ceilings". `prova_extfs` met "nessuno slot di montaggio libero" at its fourth ext
  volume. Now each table is an array of pointers to slots that doubles when it is full, as the
  open-file table since 0.282 (`kernel/include/posti.h`): a slot never moves, the old array is
  not freed under whoever is reading it. The ceiling is the kernel heap.
- **The ext4 write module keeps its state for a volume in the volume** (the journal, the
  checksum parameters, the superblock it owes), not in tables as long as the old ceiling: the
  ext2 interface is now ABI 5, and `ext4.mod` must be the one of the same kernel (it already
  was).
- `mount` and `automount` explain the new error (the kernel has no memory for another mount)
  and say that "nessuno slot di montaggio libero" is a kernel up to 0.342.
- **`tools/prova_montaggi.sh`**: a disk with eleven logical partitions made on Linux (3 ext2,
  3 ext4, 5 FAT16), all mounted together from the CD (with cd0, `/rdboot` and `/proc`: 14
  mount points), a file written and read back on each, all unmounted, two mounted again;
  Linux's e2fsck and fsck.fat find every volume clean with the file in it. 18 out of 18 at 32
  and 64 bit. Still fixed, written in voce 50: `BLK_MAX_DEV` 16 block devices,
  `MBR_MAX_PART` 16 partitions a disk, `FAT_MAX_OPEN` 16 open FAT files.
- On the bench PC (17/11): installed with netupdate from the local server, the kernel's
  fingerprint the one published, rebooted; it starts from hd2p1 (ext4) and `netupdate
  -verifica` finds everything in order. Eleven volumes at once only in QEMU: that PC has
  one disk.

### cpufreq reads the two pairs a Core 2 declares, and writes nothing (kernel 0.342, voce 78) — tested on the bench PC

- **On a Core 2 (family 6, models 0Fh, 16h, 17h, 1Dh) with SpeedStep** the kernel reads the two
  ratio/VID pairs the processor declares, as coreboot's speedstep does: the highest from
  IA32_PERF_STATUS (198h, bits 44:32), the lowest from MSR_THERM2_CTL (19Dh, bits 12:0), the bus
  from MSR_FSB_FREQ (CDh). It prints them in dmesg with the MHz, the pair in use now and the raw
  registers (198h, 199h, 19Dh, 17h, CDh), and **writes nothing**: `cpufreq.drv` says "Core 2: le
  coppie massima e minima sono lette". It is the user's choice: only the two declared pairs, and
  using them only after the numbers have been looked at on the real machine (the Q9650 of the
  bench PC).
- **The dmesg line of the states lists the n there are**: "2 stati: 2100 1050 0 0 MHz" made two
  states look like four, two of them broken.
- QEMU does not pass EIST even with `-cpu Penryn,+est` (measured): there the model 17h is seen and
  nothing stops; the Core 2 path itself is seen only on the bench PC. `tools/prova_cpufreq.sh`
  has the Penryn run, and checks the kernel version from `version.h` (it still asked for 0.311).
- **On the bench PC (Q9650, 17/11)**: model 17h, SpeedStep on from the BIOS, bus 333 MHz;
  highest 9 x VID 26h (2997 MHz), lowest 6 x VID 16h (1998 MHz), now 9 x. Whether and how to
  drive the two pairs is the user's decision.

### ExEditor prints, shows the print preview, and has a bar and a ruler for text files too (ExEditor 0.009, exwin.so 0.022, lpt.drv 0.004, voce 81) — tested in QEMU

- **File > Stampa (Ctrl+P)** sends the tab to the parallel port (lpt0) as a text printer prints
  it: 80 columns and 60 lines a page, three blank lines above, the page number at the foot, a
  form feed after each page (66 lines: they fit Letter and A4). Long lines wrap at 80, a tab
  becomes the spaces up to the next multiple of 8, accented letters go out in CP437 (the PC
  printers' set; a letter CP437 has not becomes `?`). Of an RTF only the text is printed: fonts
  on paper need a graphic printer driver, which EX-OS has not.
- **The editor never waits for the printer**: the pages go to `lpt.drv -stampa -` through a pipe
  written a piece at a time on a timer, its words come back through another pipe, and the last
  one ("lpt: N byte alla stampante", or what went wrong) goes in the status line or in a
  message. A printer out of paper keeps lpt.drv 30 s; the editor keeps working. No temporary
  file: a live CD has nowhere to write one.
- **File > Anteprima di stampa** shows the same pages on an A4 sheet, one at a time: Prima/Dopo,
  PgUp/PgDn or the arrows; Stampa from there prints.
- **lpt.drv 0.004: `-stampa -` reads the standard input** (`cat f | lpt.drv -stampa -`).
- **Text files have the bar too**: Nuovo, Apri, Salva, Taglia, Copia, Incolla, Annulla, Cerca;
  and a **ruler in character columns** with the tab stops every 8 and a mark on the caret's
  column. The Formato menu is grey on a text file (it is for RTF), and on an RTF the entries that
  do not work there yet (undo, find, replace) are grey.
- **Tab writes a tab in the text** and the columns line up under the ruler: the area draws a tab
  up to the next multiple of 8, and the cursor, the selection and the click count screen columns.
- **exwin.so 0.022**: `ex_textarea_set_tab(area, n)` (n > 1: tabs drawn as stops every n columns,
  and Tab goes to the area instead of moving the focus; 0 or 1 as before),
  `ex_textarea_get_column` (the caret's screen column), `ex_menu_enable(menu, id, si)` (grey
  entries, drawn but not chosen). A program linked with the stub runs on an older exwin.so too:
  the three just do nothing there.
- In QEMU at 32 and 64 bit: `/boot/help.txt` printed from ExEditor to QEMU's parallel file is,
  byte for byte, what a script on Linux makes with the same rules (30 pages, 81239 bytes), with
  the menu and with Ctrl+P. `tools/prova_lpt.sh` 28 out of 28 (the new check: `-stampa FILE`
  then `cat | -stampa -`, the file twice), `tools/prova_rtf.sh` 6 out of 6. On a real printer:
  to be tested.

### lpt.drv finds the PCI parallel cards (lpt.drv 0.003, voce 98) — tested

- **After 0x378, 0x278 and 0x3BC, every device of class 07.01** that `pci.drv` knows. A PCI card
  has no base+0x400: its ECR is in a BAR of its own. The SUNIX/Lenovo 1fd4:1999 (subsystem
  17aa:0100, like the SUNIX 4008A) keeps the port in BAR1 and the ECR in BAR2, as Linux's
  `parport_serial` says; any other card gets its first two I/O BARs, and the probe decides. A PCI
  line is shared and level-triggered: no IRQ unless `-irq:N` asks for it (`-avvia` names the
  line).
- **The probe takes the port if the data OR the control register reads back**, as Linux's
  `parport_SPP_supported`: on the SUNIX card nSelectIn always reads 0 (0x0C written, 0x04 read).
- **What was written to the control register is kept in memory** (Linux's `priv->ctr`), and
  printing, edges and `-dati`/`-controllo` start from it: reading it back, the SUNIX card lost
  pin 17 at every byte printed.
- **`-dati` and `-controllo` said "0x00, 0x00"**, and `-prova-onda` could not see an interrupted
  wave: the answer was read after the one of LASCIA had overwritten it (since 0.001).
- On the bench PC (64 bit, MCP73): `lpt0: 0xdc00, SPP PS/2 EPP ECP (PCI, ecr a 0xd882)`, `-dati`
  read back by `-pin`, `-id` and `-stampa` with nothing attached give up with their message.
  The wave of 2000 half-waves of 200 us on the real port: worst delay 4.8 us, none over 10 us;
  run again while ExWin was starting, 22.8 ms (188 over 10 us), the reserved processor still
  gets the timer's tick (not measured). `tools/prova_lpt.sh` 14 out of 14 at 32 and 64 bit.

### munmap can no longer stop the machine (kernel 0.341)

- **`munmap` checks the end of the range too**, as `mmap` and `mprotect` already did. Until 0.340
  it checked only the start: `munmap(0xBFFFF000, 0x44001000)` at 32 bit went over the kernel's
  pages, wrapped round to the kernel's memory and freed its physical pages, and the machine
  stopped ("PMM: pagina fuori range"). Any user could do it. Now it is `EINVAL`. Found while
  rereading item 17 of `analisi_kernel.txt`, tried first in QEMU (the machine really stopped);
  `tools/prove/varchiprova.c` has both cases.
- **The 12-hour clock**: with a CMOS in 12-hour format midnight stayed 12 instead of 0. And the two
  CMOS ports (index and data) are used with interrupts off: a process switch in between made one
  register be read in place of another (item 77).
- **A program starts with its registers at zero**: on the first entry into ring 3 the general
  registers held kernel values (its addresses, at 32 and 64 bit). Now they are zeroed; only RDI
  stays at 64 bit, a thread's first argument (item 77).
- **Lost interrupt notices are counted**: when a driver's mailbox is full the notice drops, and
  until 0.340 nobody said so. Now the first drop goes in the log ("IRQn: notifica caduta per PID
  p") and `/proc/interrupts` shows `cadute N` beside the count. It is the measure for item 14 (a
  card that goes silent after a lost notice).
- **Item 76 verified**: a file deleted while open can be read and written until it is closed
  (it has been so since kernel 0.268). The new test writes 1 MB after `unlink` and meanwhile
  makes the name again with another file: right on ext2 and FAT32, 32 and 64 bit
  (`tools/prova_aperti.sh`). Also verified that `rmdir /a/.` does not leave a half-deleted
  directory on FAT.
- **A shell on a pipe no longer restarts the system** (sh 0.013). A `/bin/sh` started without
  arguments with stdin on a pipe (`echo command | sh`, the interruption test of `libctest`)
  believed it was the boot shell and ran `/boot/avvio.sh` and `/boot/autoexec.sh` again: every
  driver a second time. On the test PC the second network driver took the network from the first
  and the machine stopped answering. Now the boot shell puts `EXOS_AVVIO=1` in the environment,
  and whatever descends from it does not redo the start.
- **libctest 0.004 writes its files in the directory it starts from**, not in `/`: from a CD the
  root is read only and a third of the checks failed for nothing (started from `/` it does as
  before). Checks brought up to date: `sbrk` asks 2 GB twice (one fits under the 3 GB ceiling,
  two do not) and gives them back; `rename` across directories moves or says ENOSYS/EXDEV; the
  `mmap` of a file has its bytes with the static libc (which copies it since October) and says ENODEV with the shared one, never zeros. From `/a` in QEMU: 354 checks
  out of 354, at 32 and 64 bit.
- **Tried on hardware** (test PC, 64 bit, ext4 disk): updated from 0.340 with
  `netupdate -check -yes` from the local server, kernel fingerprint equal to the published one,
  `netupdate -verifica` all right. `varchiprova`: munmap gives EINVAL and the machine stays up;
  `fusoprova` right; the certificate made by the package's openssl (relinked to the 0.340 libc)
  has the right UTC time and Linux verifies it.

### Programs get the real universal time: EX-OS knows its time zone (kernel 0.340)

- **`time()` gives UTC seconds**, comparable with any other machine (kernel 0.340). The machine's
  clock stays in local time, as on a PC that also boots Windows; the kernel knows the zone
  (`/boot/fuso.cfg`, read at boot, written by `date -fuso:`, by default UTC+1 with European summer
  time) and the libc converts: `localtime()` gives local time back with summer time, `mktime()`
  the other way, `strftime` writes `%z` and `%Z` (`+0200 CEST`), `tzset`, `timezone`, `tzname`
  and `gettimeofday` tell the zone. Until 0.339 `time()` counted local time as if it were UTC: a
  certificate made with `openssl` in EX-OS was born an hour in the future and Linux refused it
  ("not yet valid"). **tested in QEMU** (tools/prova_fuso.sh, 32 and 64 bit: both summer time
  changes, mktime of the missing and of the repeated hour, new files, /boot/fuso.cfg read at boot)
- **File times are UTC**: on ext2 and ext4 the inode keeps UTC, as Linux writes it; FAT keeps local
  time, as Windows writes it, and `stat` converts it; a CD states its zone and that is used.
  **tested in QEMU**
- **`date -fuso:` applies at once**, without a reboot; from a CD, where `/boot` cannot be written,
  it holds until switch-off. `date -fuso` also shows the zone in use when it differs from the file.
- ! Programs linked to the old libc still count local time as UTC until they are relinked; the
  update brings them relinked.
- The QEMU tests start with the clock in local time (`-rtc base=localtime` in
  `tools/qemu_drive.py`), as on a real machine.
- `tools/prova_librerie.sh` and `tools/prova_openssl.sh` put the shared libraries they use on the
  disk: the EX-OS CD has none, and third-party libraries are shared since 3 November.
- **Tested on real hardware** (the test PC with the nForce MCP73 board, updated with netupdate
  from 0.328): `time()` within a few seconds of another machine's UTC, both summer time changes,
  the new file on ext4 dated in UTC, `date -fuso:+5:30,no` applying at once; a certificate made
  by the relinked `openssl` is accepted by Linux, the old one is not.
- **netupdate 0.048: the checks wait for the reboot** when the update changes the kernel. Under
  the old kernel the new programs ask it for what it lacks (the 0.339 stat): on the test PC, from
  0.328 to 0.340, every `[ -d ]` and `[ -f ]` came out false and four checks asked to create by
  hand directories that were there. Now netupdate says so and asks for `netupdate -verifica`
  after the reboot. **tested in QEMU** (tools/prova_verifiche.sh, test D: a new kernel on the
  server). `verifiche/sistema.sh` also says when `/boot/fuso.cfg` is missing.
- **Local time also where UTC stood in for local time**, searched through all the EX-OS code
  (`gmtime` equalled `localtime` until 0.339):
  - **ExJs**: `getHours`, `setHours`, `new Date(y, m, d)`, `toString`, `toLocaleString` and
    strings without a zone are local time, `getTimezoneOffset` says -60 or -120; the host gives
    the zone with `exjs_fuso_metti` (optional: an old exjs.so stays UTC), EXBrowser 0.033 takes
    it from `localtime_r`. The hour repeated in autumn counts the first time, the one missing in
    spring an hour later. **tested on the host** (`make prova-exjs`, 510 checks, 18 new with the
    Rome 2026 zone); `tools/prova_date.sh` also checks the zone, with both engines.
  - **tar** lists dates in local time, as GNU tar does (the archive keeps UTC).
  - **libctest 0.003**: the `mktime` checks were `timegm`'s (the UTC instant) and the `strftime`
    check left `tm_gmtoff` dirty; now `timegm` against `gmtime` and `mktime` against
    `localtime`, in winter and in summer.

### stat() tells the real permissions, owner, links and times, and files written on FAT have their date (kernel 0.339)

- **`stat()` and `fstat()` report what the volume keeps** (kernel 0.339): on ext2 and ext4 the
  inode's mode, owner, group, link count and three times; on /proc those of the processes. Before,
  the libc made up `st_mode` (0644, 0755 or 0555), `st_uid` and `st_gid` 0 and `st_nlink` 1,
  whatever the disk said: `chmod 600` succeeded and `stat` still said 644. FAT and ISO 9660 have
  no owners: there uid 0, one link and the usual permissions stay. The structure the kernel hands
  the libc changed (56 bytes, new calls 268 and 269); programs' `struct stat` did not. **tested in
  QEMU** (tools/prova_stat.sh, 32 and 64 bit)
- **Files created or written by EX-OS on FAT16 and FAT32 get the clock's date** instead of a fixed
  1 January 2026. **tested in QEMU**
- ! **A program linked to the old libc no longer finds any file with `stat`**: the old calls
  (106 and 108) answer "function not implemented", and the kernel log says
  `SYSCALL: '<name>' (PID n) usa lo stat di prima della 0.339: va ricollegato alla libc nuova`.
  EX-OS's own programs are rebuilt with the system; ported ones (gcc, MariaDB, Apache, Valkey, PHP,
  Firefox...) must be relinked to the new `libc.a`, and come with the update.

### Sleeps that last what they ask, a timer that looks only when needed, processes found by PID at once, CDs read three times faster, a program that exits while its threads read no longer stops the files (kernel 0.334-0.338, analisi_kernel voci 6, 21, 22, 24, 27, 28, 75)

- **A process is found by its PID without scanning the table, and a thread waiting on a mutex is
  woken without scanning it either** (voce 22, kernel 0.334): a PID -> slot table and a hash of
  the waits by (process, address), both as wide as the process table. MariaDB under load (KVM,
  1 processor): from 1854/1743/1651 to 1935/1813/1665 statements/s with 8/32/64 clients.
  **tested in QEMU**
- **The timer scans the process table only when the nearest deadline has come** (voce 21, kernel
  0.335) instead of at every tick. With MariaDB (few processes) it changes nothing: 0.334
  1992/1825/1703, 0.335 1974/1784/1695 statements/s, run one after the other. **tested in QEMU**
- **sleep, usleep and nanosleep last at least the time asked** (voce 27, kernel 0.336): a 10 ms
  sleep asked just before the beat came back almost at once, and `sleep(1)` could last 990 ms.
  Waits shorter than 10 ms still last 10-20 ms (the 100 Hz beat). **tested in QEMU**
- **Files on a CD are read three times faster** (voce 75, the ISO part, kernel 0.337): a path is
  resolved once until the next mount, and whole blocks go straight into the program's buffer, up
  to 128 KB in one command. An 8 MB file in 64 KB pieces: from 4.4 to 13.3 MB/s (QEMU with KVM).
  **tested in QEMU** (also gcc from the tools CD)
- **A program that exits while its threads are inside the kernel no longer leaves the files
  stuck** (voce 6, kernel 0.338): the threads are no longer stopped where they are, holding a lock;
  each one ends by itself on its way out of the kernel, and the main thread waits for them (2
  seconds at most). And the file lock goes to the first in line instead of a race (voce 28): with
  one processor the thread that let it go always took it back, and the others waited for minutes.
  **tested in QEMU** (`tools/prova_filimorti.sh`, 200 times, 1 and 2 processors)
- Tried and taken out: a message to an idle processor when a thread becomes ready (voce 24). A
  woken thread was taken in microseconds instead of 10 ms (`tools/prova_palla.sh`: from 117 to
  47729 rounds a second), but MariaDB with 2 processors went worse (1641 -> 1349 statements/s with
  64 clients) because both processors fight over the single kernel lock. It waits in
  `fuori_uso/voce24-ipi.patch` for voce 30.
- New tests: `tools/prova_sonno.sh` (`tools/prove/sonnoprova.c`), `tools/prova_iso_letture.sh`
  (`tools/prove/isoletture.c`), `tools/prova_filimorti.sh` (`tools/prove/filimorti.c`), `tools/prova_palla.sh`
  (`tools/prove/pallaprova.c`, fails on purpose without the voce 24 patch).

### Less useless disk work: ext2, the ext4 journal, AHCI and FAT (kernel 0.333, ext4.mod 0.006, analisi_kernel voci 56, 63, 73, 74, 75)

- **ext2 no longer walks the path again at every read after a write** (voce 56): the path cache is
  forgotten only when a name changes (create, mkdir, rmdir, unlink, rename, mount); when only an
  inode changes, that inode is read again. **tested in QEMU**
- **Deleting a file on ext3/ext4 no longer commits the journal at once** (voce 74, ext4.mod 0.006):
  the freed blocks are held until the commit, so no new data can land in them first. A delete
  reaches the disk like any other operation: at a file's close, with fsync, or within 5 seconds;
  after a hard power-off the deleted file may come back, whole and with its own bytes. **tested
  in QEMU** (stopped half-way)
- **Waiting for an AHCI command lets the other programs run** (voce 63). **tested in QEMU, to be
  tested on the laptop and the .247**
- **A FAT file read or written in pieces goes on from the last cluster reached** (voce 75) instead
  of walking its chain from the start: big copies from a USB key. **tested in QEMU**
- `kernel/loader/dynlink.c` and `drvmgr.c`, never called, are in `fuori_uso/loader/` (voce 73).
- MariaDB under load (QEMU with KVM, 1 processor, IDE disk, ext2): from 1952/1662/1624 to
  1972/1811/1701 statements/s with 8/32/64 clients, but p95 with 32 and 64 clients went up (from
  40 and 78 to 64 and 131 ms); one run only, `tools/stress/risultati/20261113-*`.
- New tests: `tools/prova_nomi.sh` (`tools/prove/nomiprova.c`), case D of
  `tools/prova_giornale_tempo.sh`.

### A paste into telnet or ssh is no longer cut, floppy files opened twice, a real random generator (kernel 0.332, telnetd 0.014, sshd 0.002, analisi_kernel voci 53, 55, 67, 70)

- **A paste into telnet or ssh is no longer cut at 1 KB** (voce 53, telnetd 0.014, sshd 0.002):
  a full pty input ate the bytes and the write said "all". Now the master takes what fits
  (4 KB, was 1 KB), gives `EAGAIN` when full, `poll` says `POLLOUT` only with room, and the two
  servers keep the rest and send it again. Ctrl+C always goes through. **tested in QEMU**
- **Two handles of one floppy file are one file** (voce 70): the second rewrote its old copy of
  the directory entry and lost the clusters of the first; a file deleted while open is read to
  the end and its clusters freed at the last close; a rename is no longer undone. **tested in QEMU**
- **The random numbers come from a generator** (voce 67): SHA-256 over the pool, RDRAND only
  reseeds it, a new key after every request; without RDRAND (Core 2, the .247) reading the
  pool no longer told the next numbers. **tested in QEMU** (`-cpu core2duo`)
- **The pty reads the program's bytes and termios with interrupts on** (voce 55): a page in the
  swap faulted inside the critical section. **tested in QEMU**
- New tests: `tools/prove/ptypienoprova.c`, `tools/prova_floppy.sh`, `tools/prova_caso.sh`.

### A bad pointer kills the program, not the machine, and twenty more kernel holes closed (kernel 0.331, analisi_kernel)

- **A program that hands the kernel a pointer to nothing dies alone** (voce 5): the page fault
  inside the system call was a kernel panic; now "PF: PID n ... passed a bad pointer" and the
  program ends with -14, the machine goes on. **tested in QEMU**
- **`O_EXCL`** (0x80, voce 47): `open(O_CREAT | O_EXCL)` of a file that exists gives `EEXIST`, on
  ext2/ext4 and FAT; `mkstemp` and `shm_open` use it. **tested in QEMU**
- **The holes of a FAT file are zeros** (voce 71): writing past the end of a file on a FAT
  stick showed what was on the disk before, pieces of deleted files. New clusters are zeroed
  when the write does not cover them; `tools/prova_fatbuchi.sh` (new). **tested in QEMU**
- **Only drivers bind interrupts, only one's own processes go to the foreground** (voci 13,
  52, 43 for the console): `irq_bind`/`irq_fronti` from a program give `EPERM`, `console_setfg`
  and the pty foreground of somebody else's process `EPERM`. **tested in QEMU**
- **The console parser takes no more than 9999 and stays on screen** (voce 64):
  `ESC[2147483600B` wrote outside the text buffer. **tested in QEMU**
- **A failed `exec` leaves the program whole** (voce 10), **waitpid and thread_attendi miss no
  wake-up** (7), **an unmapped page gives back its swap slot** (12), **no user page below
  64 MB and the ELF size check at 32 bit too** (61), **a ring 3 disk driver cannot answer
  more sectors than asked** (50), **a damaged FAT12 or ext4 extent tree is refused instead of
  looping or reading outside** (65, 66). **tested in QEMU**
- **Threads and processes** (voci 8, 9, 18): the TLS image of a new thread has its own lock,
  a thread that fails to start gives its stack pages back, two processes never get the same
  PID and the process count in `sched_dump` no longer climbs. **tested in QEMU**
- **Libraries, ring 3 disks and locks** (voci 69, 68, 51, 54): a library page copy cannot be
  mixed with another program's, a failed hook frees the process's copy and not the library's
  page, a USB disk box is freed when the program using it dies, and the disk, file and pty
  locks give the interrupt flag back as they found it. **tested in QEMU**
- `tools/prove/varchiprova.c` grew the new cases; `tools/prove/tlsfiliprova.c` (new): two
  programs with different `__thread` images make 300 threads each at the same time.

### An ordinary user can no longer read or write the kernel, nor write a file opened for reading (kernel 0.330, analisi_kernel voci 1-4 and 46)

- **System call pointers below 64 MB are refused** (`EFAULT`): that is the kernel, mapped in
  every address space, and `write(1, (void *)0x100000, n)` printed its code while `read()`
  overwrote it. **tested**
- **The access mode of an open counts**: `write`/`pwrite`/`ftruncate` on `O_RDONLY` give
  `EBADF`/`EINVAL`, `read`/`pread` on `O_WRONLY` `EBADF`; `open` asks write permission for
  `O_TRUNC`, `O_APPEND` and `O_RDWR` (read and write), `truncate` asks write permission. Before,
  opening `/boot/utenti` read-only and writing to it worked. **tested**
- **`cld` in the 32-bit entries**: a program interrupted with the direction flag set made every
  `rep movs` of the kernel copy backwards. **tested**
- **kmalloc, kfree and the page allocator with interrupts off**: the kernel is preemptible, and
  two processes could be halfway through the free list, or take the same page. **tested in QEMU**
- **A lock held by a dead thread is taken over** (file, disk, shm, address space), with an
  error in the log: a thread made zombie inside a read kept the file lock, and no file opened
  any more. **tested in QEMU**
- `tools/prove/varchiprova.c` (new): the holes tried as uid 1000, 0 NO at 32 and 64 bit;
  `tools/prove/filimorti.c` (new): 200 children killed while 8 threads read, 200 out of 200.

### The GeForce 210 with its 2D engine, a driver for the NV4x, and `shutdown -r` that reboots (kernel 0.327-0.329, nv50.drv 0.011, nv40.drv 0.005, sh 0.012, voce 99)

- **nv50.drv drives a dedicated GT218 (GeForce 210, N210) on VGA**: `-modi`, `-provamodo LxA`,
  `-modo LxA`, `-install LxA` (the mode and the `accel2d` service at every boot). VESA timings
  packed as G80CrtcDoModeFixup does, the single-stage PLL of the GT21x. Seen on the .247
  (MCP73 + Q9650): 1024x768 clean, ExWin and Firefox "smooth, no jerks". `-2dmisura`: the
  CPU writes 2.8 GB/s, the engine fills 1.1 GB/s and copies only ~100 MB/s whatever the
  shape (being looked at: probably the linear surfaces). **tested**
- **nv40.drv 0.005**: the 2D engine of the NV4x (GeForce 7100 IGP of the MCP73), its stolen
  RAM found with a marker, `-2dservizio`, `-install`. The IGP's display flickers with FIFO
  bands at every mode tried: on that board the N210 is the way. **tested, flicker open**
- **Kernel 0.328**: the page 0xD000 (Stage 2's E820 map, VBE modes, card strings) is kept by
  the PMM: with 4 GB of RAM and more the kernel took it before copying it, and
  `svga.drv -lista` said "0x0 0 bit". **Kernel 0.327**: `mmio_map` maps 0xA0000-0xFFFFF too
  (the video BIOS of an IGP). **tested**
- **Kernel 0.329: leaving ExWin on a driver's framebuffer** (nv50, nv40) no longer goes to VGA
  text mode 3, which those displays ignore — the screen kept the last frame and the machine
  looked frozen. The framebuffer is wiped and the console redrawn in it. **to be tested on the .247**
- **`shutdown -r` reboots** (sh 0.012): the shell's built-in `shutdown` ignored -r and powered
  off. The ACPI power-off follows ACPICA (GPEs off, wake status cleared, PM1 control
  read-modify-write, SLP_TYP then SLP_EN), and prints the PM1a registers if the machine stays
  on (the MCP73 did). **to be tested on the .247**

### A script and its background child no longer wipe each other's lines (kernel 0.326, sh 0.011, voce 94), and `mount` shows /proc as proc (kernel 0.325, mount 0.004, voce 93)

- **The position of an open file is shared**, as POSIX wants, by every descriptor that came
  from the same open: `dup`, `dup2`, spawn and fork. It lives in the VFS handle
  (`VfsPosizione`), which `vfs_dup` already shared; so does its lock, taken over if its holder is
  gone. Before, each had its own: `sh x.sh > log &` with a background program inside lost the
  parent's lines (seen on the laptop on 9/11).
- **The shell writes each line with one `write`** (`echo`, messages, the echoed line of a
  script): with two processors parent and child really write at the same time, and a line
  written in pieces came out mixed with the other's.
- **`mount` shows "proc"** for `/proc` instead of "FAT4294967295": `mountinfo` gives type 10
  (`VOL_FS_PROC`); toolinst 0.006 names it too, and ISO 9660.
- `tools/prova_sottofondo.sh` (new): 40 lines of the script and 40 of its background child in the
  same file, on ext2 and FAT16, at 32 and 64 bit, with one and two processors: 80 out of 80.

### No edge lost with two processors, and the parallel port without system calls (kernel 0.324, lpt.drv 0.002, voce 98)

- **The end of interrupt before the lock.** `irq_prima` (`kernel/arch/x86/isr.c`), called by the
  interrupt entries before the kernel's lock, notes the instant, sends the end of interrupt and
  puts an edge in its ring (under a lock of its own). The end of interrupt used to go after the
  lock: an interrupt waiting there (the timer, a disk) kept its bit in service in the PIC and
  blocked IRQ 7.
- **Processor 0 waits for the lock with the edge lines open**, while some line is in edge mode:
  for that time the PIC has a mask with only those lines, the APIC's priority is raised, and an
  edge that came during the wait is notified as soon as the lock is taken. With no line in edge
  mode the wait is the one of before.
- **The PIC of both kernels in one file**, `kernel/arch/x86/pic.c`, with the mask kept in memory
  and a lock for the chip.
- **The I/O bitmap in the TSS** (`SYS_IOPORT_DIRETTO` 267, `ioport_diretto()` in libc): the windows
  `ioport_bind` gave a driver open to `in`/`out` in ring 3 while it runs, and close at every
  context switch. It gives no new port. lpt.drv 0.002 uses it.
- `tools/prova_lpt.sh`: 13 out of 13 at 32 and 64 bit with one processor. With `-smp 2`, six runs:
  300 edges out of 300 in four, 299 and 298 in the other two (the test sends them 60-100 us apart;
  297 before). The wave: worst delay 58-254 us instead of 1.3 ms, once 1.9 ms. Not tested on
  real hardware yet.

### One driver for the parallel port (kernel 0.323, lpt.drv 0.001, voce 98)

- **`/dev/lpt.drv`**: one driver for everything on the parallel port (printers, the Iomega ZIP,
  scanners, the Commodore datasette through a C64S-style adapter, prototype boards). `-avvia` finds
  the ports (0x378, 0x278, 0x3BC) and what they can do (SPP, PS/2, EPP, ECP) and starts a service
  per port (`lpt0`...); one client at a time holds it. It gives the basic operations: printing with
  the Busy/nStrobe handshake (`-stampa FILE`), the raw registers (`-pin`, `-dati:V`,
  `-controllo:V`), the IEEE 1284 Device ID in nibble mode (`-id`), the edges of nACK with their
  instant (`-fronti:S`), a wave on the data lines with given half-wave times (`-prova-onda:N:US`).
  `-install`/`-remove`. Protocol in `drivers/lpt/lpt_proto.h`. `help lpt`, manual 4.9.
- **Kernel 0.323, IRQ edges with their instant** (`SYS_IRQ_FRONTI` 266, `irq_fronti_*` in libc):
  the stubs note the fine clock (TSC, or PIT on a 486) before waiting for the kernel's lock; a line
  in this mode keeps every edge in a ring the driver reads, notifies once until read, and is not
  masked between edges. Only for the sole owner of an edge line. A "spurious" IRQ 7 or 15 on such a
  line is counted as an edge (the request went down before it was taken).
- The datasette's wires and timings come from the mtap and ptap programs, read only as
  documentation: nothing of their code is in EX-OS. The datasette program is voce 96.
- `tools/prova_lpt.sh`: in QEMU with `-parallel file:`, 12 out of 12 at 32 and at 64 bit with one
  processor: `/boot/help.txt` printed byte for byte, 300 edges out of 300, the wave played.
  ! With `-smp 2`: 300 out of 300 at 32 bit, 297 out of 300 at 64 (294 at 32 before spurious IRQ 7 counted as edges): processor 0
  waits for the kernel's lock with interrupts off, and two edges in that wait become one interrupt
  in the PIC. The wave was at most 0.26-1.3 ms late. Not tested on real hardware yet.

### Exilla writes Chinese, Japanese and Korean (package font-cjk, netupdate 0.047)

- **The fonts.** The new netupdate package `font-cjk` brings Noto Sans CJK 2.004 and Noto Serif CJK
  2.003, regular and bold, into `/exwin/font` (90 MB, SIL OFL 1.1). Each file is a collection with
  Japanese, Korean, Simplified, Traditional and Hong Kong Chinese (and the Sans one also the
  monospace faces): four files cover all of it, and Gecko makes the other weights. Before, Exilla
  drew those pages as boxes.
- **It comes with Exilla**: `netupdate -install:exilla` wants it (`vuole = font-cjk` in the
  catalogue); alone, `netupdate -install:font-cjk`. Like Exilla it has its own list and 16 MB pieces,
  so `-check -yesall` does not bring it to machines without Exilla. Who had Exilla already asks for
  it: the new check `verifiche/exilla.sh`, at the end of `-check`, says so.
- **netupdate 0.047**: a separate list was downloaded only for the package asked for, not for the
  ones it wants; with 0.046 `font-cjk` would have been installed without its files.
- **Which font for each language**: `defaults/pref/exos-cjk.js` in the Exilla package tells Gecko that
  Japanese `serif` is Noto Serif CJK JP, `sans-serif` Noto Sans CJK JP, and so on for Korean and
  Chinese; without it a page asking for serif got the Sans.
- **Where from**: `tools/font-cjk/prepara.sh` downloads the two archives from the notofonts/noto-cjk
  releases, checks the digests (`tools/font-cjk/IMPRONTE`: GitHub gives none) and takes the four
  files; `tools/mknetinst.sh` publishes them.
- **Tested** in QEMU at 32 and 64 bit with two processors: Exilla draws Chinese, Japanese (serif
  too) and Korean (`tools/exilla/prova-gecko.sh`); `tools/prova_font_cjk.sh` 4 out of 4: from a disk
  installed from the CD `-install:exilla` brings the 5 files with the right digests, the register
  has `[font-cjk]`, the check says fine and, with a font removed, says `-install:font-cjk`. **To
  test** on the laptop.

### Two processors no longer stop the disk for good (kernel 0.322)

- **The fault.** With two processors at work (the default since 0.319) a program with several
  threads reading and writing files could stop the whole system: every file waited for the disk,
  and the disk was held by `e1000.drv`, which never touches it. Kernel code can be switched away by
  a tick and come back on the other processor; the kernel read "who is running" as the processor's
  number and then that processor's entry, and between the two it could move, getting the process
  of the processor it had just left. So a thread that had taken the disk lock gave it back in
  someone else's name, the give-back was refused, and the lock stayed taken.
- **The fix.** The running process is read with interrupts off, so it cannot move in between. The
  batch of pages freed by `munmap` had the same weak point (it belonged to the processor) and now
  belongs to the process.
- **Found with a new test**, `tools/prova-letture/prova-letture.sh [32]`: known files read back with
  `read`, `pread` and `mmap` while other threads and processes write, grow, rewrite and delete new
  ones, with plenty of RAM, with little RAM, and on ext4. Before the fix it stopped one time in two or
  three at 64 bit; after it, six runs in a row ended with no error. The guard's probe now also says
  where the disk lock was taken, and the kernel says once if someone gives it back without holding it.
- **The libc's locks no longer change `errno`.** `pthread_mutex_lock`, `pthread_cond_wait` and
  `sem_wait` wrote EAGAIN into `errno` when the lock changed just before going to sleep; with two
  threads really at once (0.321) that happened almost every time, and `tools/prova_moltifili.sh`
  found 377 threads of 382 with their `errno` changed. Now the waits inside the libc leave it alone,
  as glibc does. And a thread taking its `errno` place for the first time uses compare-and-swap, so
  two threads starting together on two processors can no longer take the same one.
- **Tested** in QEMU at 32 and 64 bit with two processors, and **on the laptop** (two cores): the
  same test for 60 s, no error and no hang.

### Sending is no longer held to 4 KB, and TCP has congestion control (ip.drv 0.024, ipcfg 0.006)

- **The send queue grows.** Up to 0.023 a connection had at most 4 KB in flight on the way out:
  towards a server 50 ms away that meant about 80 KB/s, whatever the line. A connection now starts
  with the 4 KB it has inside and takes a 63 KB queue only the first time that one is full, so a
  request or a short answer costs nothing more. At most a sixteenth of the RAM goes to large
  queues; past that a connection keeps working with 4 KB. `ip.drv -W KB` (4 to 63) chooses the size.
- **Congestion control (RFC 5681, 6582, 6928).** Slow start from ten segments, one segment more per
  round trip after the threshold, a retransmission at the third duplicate ACK (fast recovery, with
  NewReno's partial ACKs), and on a timeout one segment and slow start again.
- **Two old faults found on the way.** After a timeout, an ACK that jumped past what was being sent
  again left the connection silent until the next timeout. And the receiver kept at most 8 segments
  out of order, even when they followed one another: after a loss the ninth was thrown away. Now the
  segments that follow one another make one tract (`drivers/ip/tcp_rx.inc`).
- **No more 120-byte segments.** A `write()` reaches the stack 1520 bytes per message, and each
  message left as a full segment plus a 120-byte one. The libc now says how much of the write is
  left, and the stack waits for it before cutting a short segment. A write that ends goes at once.
- `ipcfg` shows `TCP rimandati` (sent again at once / when the timer expired) and `TCP code grandi`.
- **Tested in QEMU** with `tools/prova-invio/prova-invio.sh` (64 and 32 bit): two EX-OS machines
  joined by `rele.py`, a cable with 25 ms each way, 20 Mbit/s and a router queue. 2 MB, every byte
  checked: 853 KB/s on a clean line (57 KB/s with `-W 4`, as up to 0.023), and 464 KB/s with 1% of
  the frames lost (46 KB/s before the two fixes). **Tested on the laptop** (nForce, 100 Mbit, kernel 0.322) against a PC on the LAN, 16 MB three
  times each way: PC to laptop 8.3-8.5 MB/s with no retransmission from the PC (it used to resend
  about 20% of the segments), laptop to PC 11.2-11.5 MB/s, the line full. **To be tested** over the
  Internet.

### The CPU frequency follows the load (kernel 0.311, cpufreq.drv 0.001)

- **The kernel lowers the clock, and with it the voltage, when there is little to do**
  (`kernel/arch/x86/cpufreq.c`). Until 0.310 the only saving was the `hlt` of the idle task, always
  at full clock. At the tick of every working processor the kernel counts the idle ticks of the last
  100 ms: at 80% load or more it goes to the fastest state at once, below 30% it steps down one state.
  Each processor writes its own MSR: no messages between processors.
- **Which processors:** AMD family 10h and later with hardware P-states (the Athlon QL-64 of the
  laptop is family 11h) and Intel Sandy Bridge and later with SpeedStep. Without an ACPI interpreter
  the table comes from the processor itself (AMD MSR C001_0064+, Intel MSR_PLATFORM_INFO). Nothing is
  touched in a virtual machine, with a TSC that is not invariant (the kernel's timeouts are measured
  with the TSC), with SpeedStep off in the BIOS or with Intel HWP on: `cpufreq.drv` says why.
- **`/dev/cpufreq.drv`**: shows the states and where each processor is; `-auto`, `-max`, `-min`,
  `-fisso:N`, `-spento`, `-guarda`; `-install` writes `cpufreq.drv -auto` in `/boot/avvio.sh`. At boot
  the mode is `spento`: nothing changes until it is asked. `help cpufreq`, manual 4.9.
- `tools/prova_cpufreq.sh`: in QEMU at 32 and 64 bit, with and without the hypervisor bit (nothing
  breaks, the reasons are right, -install and -remove), 16 out of 16.
- **Tested on the laptop** (Athlon QL-64, 4 November): the kernel finds 2 states, 2100 and 1050 MHz;
  `-min` goes to 1050, `-max` to 2100; with `-auto` it stays at 1050 when idle, goes to 2100 at 100%
  load for the whole of a 9-second `sha256sum` and comes back to 1050 the second after.
- ! **Only the first processor**: the laptop's second core is started but does not run tasks yet
  (`SMP: ... 0 dei quali lavorano`), so it has no tick and its P-state stays where the BIOS left it.

### C++ as shared objects, and a loader with no fixed number of libraries (voce 85, the way to Qt 5)

- **`libstdc++.so.6` and `libgcc_s.so.1`** (`tools/librerie-exos/cxx-condivise.sh`, new): Qt is a set of
  C++ shared objects, and they need the C++ runtime below them as shared objects too. The
  `libstdc++.a` of the toolchain is not PIC, so it is built again with `-fPIC` next to it (the `.a`
  stays for `-static` programs). The **exception unwinder is one for everybody**: the static libgcc
  builds it hidden, so every `.so` would get a private copy that knows only its own unwind tables,
  and an exception crossing two libraries would end in `terminate()`. Its four files are compiled
  again without the hidden flags into `libgcc_s.so.1`, and the specs
  (`tools/gcc-exos/specs-condivise.sh`) take `-lgcc_s --as-needed` where the sysroot has it. Both go
  in `/lib` of the CDs, like `libm.so.4`. A C program still comes out static.
- **The loader has no fixed limits** (`lib/libc_dl.c`): 32 libraries per program, 16 `DT_NEEDED` per
  library, 32 TLS modules, 256 thread blocks, 24 program headers and 200-byte paths are gone; the
  tables grow (the ones read without the lock are not freed when they grow, so a reader on the old
  copy still reads valid memory). VLC with its Qt interface loads more than 32 libraries. Also fixed:
  the first `__thread` variable exported by a library (offset 0) was "undefined symbol".
- **Tested in QEMU at 64 bit**: `tools/prova-dl/prova-cxx.sh` (new): an exception of the library caught
  in the program, one of the program thrown through a frame of the library, `std::bad_alloc` from
  `libstdc++.so`, `std::thread`, `std::mutex`, a guarded static: 8 of 8. `tools/prova-dl/prova-tante.sh`
  (new): 40 and 100 libraries, 8 threads, every `__thread` right, then `dlopen` of one more: OK.
  ! At 32 bit the toolchain of the build machine had no threads (Thread model: single), and Qt needs
  them: `tools/exilla/gcc-fili.sh` rebuilds it first.

### VLC is in the start menu (vlcapri 0.001, voce 79)

- **VLC installed from ExPackage did not appear in the Program Manager**: netupdate writes a menu
  entry only from the `menu` key of the catalogue, and the `[vlc]` group of `tools/iso/strumenti.txt`
  had none. Now it has `menu = Multimedia/VLC | /exos/bin/vlcapri | /exos/share/vlc/vlc_64.ico`
  (the `menu` key is documented at the top of that file).
- **The entry starts `vlcapri`, not `vlc`**: the Program Manager starts an entry with no arguments,
  and VLC with no file and without its Qt interface would open its line interface on a console that
  is not there, running and invisible. `vlcapri` (`exwin/bin/vlcapri`, part of the vlc package like
  the exilla launcher) shows the "Apri" dialog, warns if the sound is off, and starts
  `vlc -I dummy --play-and-exit <file>`. `tools/librerie-exos/su-cd.sh` puts it in `/exos/bin`,
  and the icons in `/exos/share/vlc`, when VLC is built.
- **The icon** comes from VLC's own `share/icons/256x256/vlc.png`, converted by `tools/png2ico.py`
  (new, pure Python) to the ICO of ExWin at 64 and 128 pixels (`tools/vlc-exos/icone`).
- The 64-bit system no longer carries `/exwin/bin/exilla` and `/exwin/bin/vlcapri`:
  `costruisci-utente64.sh` builds every `exwin/bin/*`, and `tools/mkiso64.sh` now leaves out the
  launchers of the packages.
- **Tested on the laptop**: `netupdate -check -yes` brought `vlcapri` and the icons to the VLC
  already installed and wrote the entry; from the desktop, Avvio > Multimedia > VLC, the cone icon,
  `gizmo.mp4` chosen in the dialog: video in a window and sound, the window closes at the end.
- **The red cross did not close VLC**: in VLC 3 the close event of a video output is a no-op
  (the FIXME in `src/video_output/event.h`). `tools/vlc-exos/src/vout_exos.c` now calls `libvlc_Quit()`
  on `WIN_EV_CHIUDI`, as closing the main window does in the VLC of other systems. Tested on the
  laptop: the cross closes it. `tools/vlc-exos/costruisci.sh` has `VLC_SOLO_COLLEGA=1`, to relink
  only (about two minutes) after changing a module of ours.
- **The window has no menu and no controls**: they are VLC's Qt interface, and Qt is not on EX-OS
  yet. The port of Qt 5 (libstdc++ shared, FreeType, HarfBuzz, libpng, Qt 5.15 with an ExWin QPA
  plugin, then VLC with `--enable-qt`) is voce 85 of the queue. (18 November: done, `vlc -I qt`.)
  ! `toolinst` (installing from the tools CD) does not read the `menu` key yet.

### The screen switches off when nobody uses it (kernel 0.312, dpms.drv 0.002, voce 78 b)

- **The kernel knows when the machine was last used** (`SYS_ATTIVITA` 262): `kbd.drv` 0.010 at every
  key and PS/2 mouse or touchpad packet, the USB mice (`usb_comune.c`: `ohci.drv` 0.009, `uhci.drv`
  0.005, `xhci.drv` 0.004) and `mouseser.drv` 0.002 call `attivita_tocca()`. One store in the
  kernel, no message per event. A USB mouse report that says nothing new does not count. On a kernel
  older than 0.312 the call is not made at all (libc asks the version once), so the new drivers write
  nothing in the log of an old kernel.
- **`/dev/dpms.drv`** (`-dopo:M`, `-spegni`, `-accendi`, `-ferma`, `-install [M]`, `-remove`): a
  small service that switches the screen off after M minutes without input and back on at the first
  key, click or movement. On NVIDIA G80 and later it powers down the SOR that drives the panel, as
  xf86-video-nv does; on every other card it blanks the picture with the VGA registers (SR01 and the
  PAS bit of the attribute controller: QEMU in a VBE mode honours only the second). `help dpms`,
  manual 4.9.
- `tools/prova_dpms.sh`: in QEMU at 32 and 64 bit, with screendumps (not keys) to look: off on
  command, back with a key, off by itself after a minute, back with the mouse; 26 out of 26.
- **Tested on the laptop** (GeForce 8200M, 4 November): `-spegni` from telnet takes the panel down,
  backlight included; a key brings it back at once with the same picture; with `-dopo:1` it went off
  by itself and the touchpad brought it back. Left installed there at 10 minutes.
- **netupdate 0.043 tested** in the same update (voce 75): the boot sector read from outside after
  `-check -yes` held the 0.312 map, equal byte by byte to `/boot/kernel.bin`; after `reboot`, 0.312
  with the disk read-write.

### The laptop's sound starts by itself, and ls lists every name (audio 0.005, ls 0.003)

- **`audio -i` did not try the laptop's card.** The NVIDIA MCP78 HD Audio (`10de:0774`, Conexant
  codec `14f1:5051`) was not in the table of `lib/audio.c`, so `audio -i` said "scheda audio non
  riconosciuta" and tried only the Sound Blaster, while `hdaudio.drv` started by hand played. No new
  driver was needed: HD Audio and AC'97 are standard interfaces. The MCP78 is now in the table, and a
  card that is not there is recognised by its PCI class (`audio_per_classe`: 04/03 `hdaudio.drv`,
  04/01 `ac97.drv`). **Tested on the laptop:** `audio -i` installs `hdaudio.drv` in
  `/boot/kernel.cfg`, after `reboot` the sound is on with no command and `audio -c` passes. In QEMU at
  32 bit with an ICH9 HD Audio: the same. The class fallback alone is **to be tested** on a card that
  is not in the table.
- **`ls` with several names showed only the first** and dropped the others without a word
  (`ls -l /exos/lib/libavcodec*` showed one file out of three). From 0.003 every name is listed in
  order; a directory among several names gets its name above it, the header is printed once, a name
  that does not exist is an error but the others are still listed. **Tested** on the laptop (64 bit)
  and in QEMU (32 bit).
- **Firefox and VLC on the laptop** (4 November): Firefox plays Vorbis, FLAC, MP3, AAC, VP8, VP9, AV1
  and H.264 (`gizmo.mp4` to the end, 166 frames): the H.264 stall of voce 77 is QEMU's only. VLC
  plays `gizmo.mp4` with sound through the EX-OS output. ! The **first** file Firefox plays after it
  starts stays at 0 seconds, whatever it is; the following ones play. Not found yet.

### The boot sector no longer goes back to the old kernel after an update (netupdate 0.043, voce 75)

- **Cause found** on the laptop, which twice after `netupdate` (2 and 4 November) started the kernel of
  before with the disk read-only. With the partition unmounted (`system -unload`, from `/rdboot`)
  `tools/prove/mappa.c` read the boot sector: it held the map of 2 November, while netupdate had
  printed the new one. On ext4 with 4 KB blocks block 0 holds both the boot sector and the
  superblock; the `ext4.mod` loaded in memory was the one from before the update (the new one was
  only in `/dev`), which up to 2 November wrote block 0 whole at the journal checkpoint, with the
  boot sector as it was before bootinstall. Since kernel 0.307 that checkpoint comes up to 5 seconds
  later. The module has been fixed since 0.310 (`al_suo_posto`, `tools/prova_mappa_giornale.sh`).
- **netupdate 0.043 calls `sync()` right before rewriting the boot sector**, and once more after: the
  journal is emptied first, so a module of before can no longer put the old map back.
- Repaired on the laptop with the recipe of `help problemi` (`modulo carica /dev/ext4.mod.old`,
  `netupdate -avvio`): the boot sector read again from outside held the 0.311 map, the sectors equal
  byte by byte to `/boot/kernel.bin`; after `reboot`, 0.311 with the disk read-write. **Tested** the
  repair; netupdate 0.043 **tested** on the laptop with kernel 0.312 (4 November).

### netupdate brings the new files of installed packages, and VLC finds its libraries (netupdate 0.042)

- **Fault found on the laptop:** up to netupdate 0.041, a file that was not on the disk counted as
  "never installed" unless it was essential, even when its package was installed. `-check -yes` left
  out the shared libraries that came with the packages already there (`/lib/libm.so.4`,
  `libz.so.1`, `libssl.so.4`, `liblzma.so.5` and more): `xmlwf` was updated and then said
  "libm.so.4: cannot open shared object file". Now a missing file of an installed package is part
  of the update, and the versioned libraries (`.so.N`) arrive before the programs. The `.so` link
  scripts of packages the machine does not have no longer arrive by themselves. **Tested** on the
  laptop: 24 files arrived, `xmlwf` starts.
- **Fault found on the laptop:** the register loaded for the comparison had fixed limits (2048
  files, 192 KB). With 3298 files, 0.041 compared only half of them ("il registro non ci sta in
  memoria: confronto parziale"): 1418 files unknown and 1655 to update instead of 255. Now the
  register is measured and allocated as large as it is. **Tested** on the laptop.
- **Catalogue:** `vlc` also needs `flac`, `ffmpeg` needs `zlib`, `flac` needs `ogg`. Without them
  `netupdate -install:vlc` installed VLC at 64 bit and it said "libFLAC.so.14: cannot open shared
  object file". All the dependencies of the 64-bit repository were checked against what each
  program and library loads (`readelf -d`).
- If a program says "cannot open shared object file" after an update: `help problemi`.

### ExPackage, and netupdate reads the whole catalogue (netupdate 0.041, expackage 0.001)

- **ExPackage** (`/exwin/bin/expackage`, menu Strumenti > ExPackage): the applications of the
  repository in a window. `[ ]` not installed, `[x]` installed, `[+]` to install, `[-]` to remove,
  `[d]` needed by a `[+]`; Enter or a double click changes the mark, and an application another one
  uses cannot be marked for removal. **Applica** runs netupdate in the background (`-remove:<app>
  -yes`, then `-install:<app> -yes`), the last line it writes is on the status line and
  Visualizza > Registro di netupdate shows all of it. **Repository > Imposta e verifica**: mode
  (HTTP, FTP, HTTPS, FTPS) and address, written with `netupdate -set:` and checked to hold a list
  of applications; if not, the old repository goes back. Changing anything needs root.
- **`netupdate -install:list -p`** one page at a time (Enter, q); `-install:list -tab` one line
  per package for programs; `-yes` after `-install:<app>` or `-remove:<app>`; `-set:<TIPO> <address>`.
- **Fault found:** netupdate read only the first 32 packages of the catalogue and 4 `vuole` each.
  With the shared libraries the catalogue has 34: apache and exilla could not be installed
  ("piu' di 32 pacchetti: ignoro il resto") and apache lost its fifth dependency. Now the arrays
  are as long as the file.
- `tools/prova_expackage.sh`: 12 out of 12 at 32 and 64 bit in QEMU. On the laptop only the new
  netupdate from /tmp (`-tab`, `-p`); expackage not tried there.

### Third-party libraries are shared objects, and programs load them at start

The rule was "every library dynamic" (30 July) and the third-party libraries had all come
out as static archives. Now:

- **Programs linked to .so files start.** `gcc prog.c -lz` with the cross compiler makes an
  ordinary dynamic ELF; the kernel ignores PT_INTERP, and before `main` the libc inside the
  program loads its DT_NEEDED with the dlopen loader (`lib/libc_dl.c`,
  `__exos_dl_avvio_programma`): COPY relocations, library constructors held until the
  program is bound, the same search path as dlopen. A missing library stops the program with
  its name and exit code 127. Only in the libc of ported software: the system's own commands
  stay static. `tools/prova-dl/prova-avvio.sh` **tested at 32 and 64 bit** (constructors, a
  copied variable, malloc from a library, `__thread` in two threads, a missing library);
  `tools/prova-dl/prova-dl.sh` still passes.
- **The compiler** (`tools/gcc-exos/specs-condivise.sh`): static only with `-static`.
- **Every C library is shared** at 32 and 64 bit, with its upstream soname: zlib, bzip2, xz,
  lz4, zstd, pcre2, expat, OpenSSL (`libcrypto.so.4`), APR, APR-util, Connector/C, Ogg,
  Vorbis, Opus, FLAC, libvpx, dav1d, FFmpeg (`libavcodec.so.63`...). `comune.sh` compiles
  everything `-fPIC`, makes the .so, and refuses one that exports nothing or uses a symbol no
  dependency gives. No symbolic links (EX-OS has none): `libz.so` is an `INPUT(libz.so.1)`
  script, as glibc does. fmt and Connector/C++ stay static (C++, no shared libstdc++).
- **`/lib/libm.so.4`** (openlibm) in the base system at 32 and 64 bit.
- **VLC** is now linked to them: 15 MB instead of 47 at 64 bit.
- **Firefox** opens the system's FFmpeg with dlopen: **AAC plays**; H.264 decodes but in QEMU
  playback stops under a second (Firefox goes to BUFFERING), not yet tried on hardware.
- Not yet: the native gcc on EX-OS still links static; Firefox 32 bit not rebuilt.

### Audio and video: the codecs, VLC, and three faults that kept every player silent (ac97.drv 0.003, hdaudio.drv 0.006, sb.drv 0.002, es1371.drv 0.002)

**Tested** in QEMU at 32 and 64 bit (`tools/vlc-exos/prova.sh 32` and `64`): VLC plays Vorbis,
FLAC and MP3 on the AC'97 card, and H.264, VP9 and AV1 in an ExWin window, then quits by
itself. On the laptop (HD Audio, codec 14f1:5051) VLC plays the sound of an H.264/AAC file
through `hdaudio.drv` 0.006 and quits; **whether it sounds right has still to be heard**.

- **The codecs as real libraries**, 32 and 64 bit, latest public versions, sources on the
  tools CD: libogg 1.3.6, libvorbis 1.3.7, Opus 1.6.1, FLAC 1.5.0, libvpx 1.17.0, dav1d 1.5.4
  and FFmpeg 9.0.2 (`ffmpeg`, `ffprobe` and the libav libraries, LGPL build), each with its
  `tools/<name>-exos/costruisci.sh`. `tools/prova_codec.sh` decodes Firefox's test files inside
  EX-OS and compares with FFmpeg on Linux: the video is identical frame by frame.
- **VLC 3.0.24** (`tools/vlc-exos/costruisci.sh`, group VLC of the tools CD). EX-OS has no
  dlopen, so its 234 plugins are linked into one program. Two outputs are new and ours: sound
  on the `audio` service (`aout_exos`) and pictures in an ExWin window (`vout_exos`). See
  `help vlc`.
- **Audio drivers.** They recognised the player by the thread that had opened the sound: a
  player that opens from one thread and starts from another (VLC, Firefox) had its start
  thrown away without a word, so nothing played and the player waited forever. The program
  now counts, not the thread.
- **AC'97.** The descriptor list had 2 entries while the controller counts 32: the third half
  of every playback was lost, 85 ms, and the clock of whoever was playing jumped. Found with a
  file in which every sample carries its own number.
- **Firefox** (`tools/exilla/prova-media.sh`, QEMU, 64 bit): Ogg Vorbis, FLAC, MP3, VP8, VP9
  and AV1 play to the end, with sound on the `audio` service and frames decoded. Before,
  the first video crashed Firefox: the HAL (wake locks) was never started, now the AppShell
  starts it. cubeb now adapts to the card: mono/stereo and the rate are converted when the
  driver grants something else than what was asked. **Not yet**: H.264 and AAC (`gizmo.mp4`,
  `.m4a` say "Failed to open media": on Linux Firefox takes them from the system FFmpeg with
  dlopen, which EX-OS has not); Firefox at 32 bit not rebuilt; not tried on the laptop.
- **libc.** `pthread_exit` now runs the `pthread_cleanup_push` handlers. Before, a thread ended
  that way kept its mutex locked, and VLC never quit at the end of a file. `sync()` is no longer
  declared to third-party code outside `<unistd.h>`: libaom and libvpx have their own.

### Dead drivers no longer write into other programs (kernel 0.309 and 0.310, chkdsk 0.004)

**Tested** on the laptop with kernel 0.310: after `system -unload`, 0 stray bytes in 512 MB
(`memsporca`) and four `chkdsk` in a row with no problem found. In QEMU at 32 and 64 bit
(`tools/prova_dma_morto.sh`, `tools/prova_zona_rossa.sh`); both fail on the code before.

- **0.310.** After `system -unload` the USB controller kept writing its frame counter, 1000
  times a second, into pages freed by the dead `ohci.drv`, and those pages went to the next
  program. That was why `chkdsk` disagreed with itself on a sane disk. DMA pages of a finished
  driver now stay out of use until the next boot; `dmesg` says how many.
- **0.309, 64 bit.** The kernel grew the stack without counting the 128 bytes of red zone, so
  a program could crash on valid code. It was a Firefox crash in NSS.
- **`chkdsk -dettagli`** names the differing blocks and inodes.

If the old kernel still runs after netupdate and the disk is read-only, see `help problemi`.

### A disk error is an error (kernel 0.308, date 0.004, netupdate 0.040)

**Tested** in QEMU at 32 and 64 bit with failing sectors (`tools/prova_lettura_errata.sh`);
the same test fails on the code before. **To be tested** on the laptop.

An unreadable block made `ext2_read` return zero bytes, the end of the file; with the
fault in an indirect block the data came full of zeros and no error; a page of a program
filled with zeros in place of code. Now the read fails and the program stops with a
`PF:` line in `dmesg`.

`date -ntp` gives up after 5 seconds, server name included. New `/bin/sync`. `netupdate`
stops and says so if the server has an older system than the one running; to go back
on purpose add `-indietro`. ! Before netupdate 0.045 (6/11/2026) this check never fired: it read the
kernel version into 64 bytes, and `osversion()` gives a block of about 130 and returns its
length, not 0. Now it reads only the `Versione:` number.

The programs of the packages with a tree of their own (`/exos/apache2/bin`, `/exos/mariadb/bin`,
`/exos/valkey/bin`, `/exos/php/bin`) arrived from netupdate 0644 up to 0.044: root runs them
anyway, a user cannot. Apache's check found it on the laptop. From netupdate 0.045 every
`/exos/<package>/bin` and `sbin` is a program directory; on a machine already installed:
`netupdate -check -yes`, then `netupdate -permessi` (see `help problemi`).

The program manager collects the programs it starts (pm 0.027): up to 0.026 every program
launched from the menu or the desktop stayed a zombie under `pm` once closed, for the whole
session (seen on the laptop: `exilla` and `exvolume`). Now `pm` collects them every 2 seconds.

At 64 bit a JPG or PNG wallpaper was not read, and neither were the images in Immagini,
Pennello and EXBrowser or the TrueType fonts: only BMP and the 8x16 system font were left.
The toolkit opens `/exwin/lib/eximg.so` and `/exwin/lib/exfont.so` when it needs them, but at
64 bit those two files were never built, and the loader (`lib/exlib/exlib.c`) still made the
32-bit call. Now they are ordinary ELF shared objects, built like `exjs.so`, and the loader
opens them with `dlopen`. Tried in QEMU at 64 bit: a JPG wallpaper from `pm.cfg`, JPG and PNG
in Immagini, the TrueType fonts in Prova font. On a machine already installed:
`netupdate -check -yes` brings the two libraries and the programs (see `help problemi`).

What Mesa asks of the libc (voce 88, the way to OpenGL and WebGL), in `lib/libc_gnu.c`, static
libc only, as the software ported to EX-OS links it: `open_memstream`, `getline`,
`getdelim`; `pthread_barrier_*`; the locale objects `newlocale`, `uselocale`, `duplocale`,
`freelocale` with `strtod_l`, `strtof_l`, `strtold_l`; `stpcpy`, `stpncpy`, `qsort_r` (the
GNU order), `reallocarray`, `secure_getenv`; `sched_getaffinity`, `sched_setaffinity`,
`sched_getcpu` and the `cpu_set_t` macros, `pthread_getaffinity_np`,
`pthread_setaffinity_np`, `pthread_getcpuclockid`; `getpriority`, `setpriority`; `fegetexcept`;
`program_invocation_short_name`. They say what EX-OS is: one locale ("C"; any other name
fails with ENOENT), programs on processor 0 (a set without it fails with EINVAL), one priority
(0; another fails with EACCES). On the way: the libc kept at most 16 open streams in its list,
and `exit()` did not flush the 17th and later ones: a program that wrote a file without
`fclose` lost its end. Now the list has no ceiling.

`struct stat` has `st_rdev` (POSIX; Mesa hashes descriptors with it): for a character device
(`/dev/null`, `/dev/ptmx`, `/dev/pts/N`) it is the device's identity, the same as `st_ino`; 0
for every other file. The field is at the end, and the struct grew: code compiled before
(libstdc++, openssl, ffmpeg and the other libraries already in the sysroots) passes the old,
shorter struct. So, as glibc does, `stat`, `lstat`, `fstat` and their `*64` have two symbols:
the headers send new code to `__exos_stat2` and the others, which fill the whole struct; the
old names stay and fill only up to `st_ctime`. Nothing has to be rebuilt, and a library rebuilt
later moves to the new names by itself. `tools/abi-bersaglio.c` has the new field.
`tools/prova-gnu/prova-gnu.sh` (18 checks, the last two on `st_rdev` and the old symbol)
passes at 32 and 64 bit in QEMU.

Mesa 26.2.6 for EX-OS (voce 88): `tools/mesa-exos/costruisci.sh [32|64]` builds `libEGL.so.1`
and `libGLESv2.so.2` with the softpipe driver, from the signed archive plus
`tools/mesa-exos/exos-26.2.6.patch`, the "exos" platform: system `exos` in meson, an EGL
driver with surfaces in memory (pbuffer and surfaceless) and in ExWin windows, a winsys
for them, Haiku's hgl frontend made portable. `tools/mesa-exos/prova-egl.sh [32|64]` links a
program to the two libraries, puts it in EX-OS under QEMU with the shared objects its
DT_NEEDED asks for, and draws a triangle with GLSL ES shaders: 8/8 at 32 and 64 bit,
"softpipe | OpenGL ES 3.1 Mesa 26.2.6".

On the tools CD and in netupdate as the group `mesa` (`netupdate -install:mesa`, it brings
zlib too): `/exos/lib/libEGL.so.1`, `/exos/lib/libGLESv2.so.2`, the headers (`EGL`, `GLES2`,
`GLES3`, `KHR`), the sources, and `/exos/bin/provaegl`, which draws the triangle and says which
of its eight checks fails. The netupdate check `tools/netinst/verifiche/mesa.sh` looks for the
libraries Mesa needs (libz in /exos/lib; libstdc++, libgcc_s and libm in /lib) and then starts
`provaegl`: "a posto" means that OpenGL works on that machine, not only that the files arrived.
A program: `gcc prog.c -lEGL -lGLESv2`. `tools/mesa-exos/prova-netupdate.sh` does it as a user
would, in QEMU, on a disk installed from the CD (see `help problemi`, MESA).

OpenGL ES in an ExWin window: `EGL_DEFAULT_DISPLAY` is the platform `exos` (Mesa's
`_EGL_PLATFORM_EXOS`, in the patch), and `eglCreateWindowSurface` takes a
`struct exos_egl_finestra` (`#include <exos/egl_exwin.h>`, from `drivers/wserver/egl_exwin.h`):
a version and two functions given by the window's owner. `misura` says how big the drawing area
is; `mostra` gets each finished frame at `eglSwapBuffers` (0xAARRGGBB, top row first), and the
owner copies it into the window's zone and tells the server. The owner, not libEGL, talks to
the server because the server's news (a resize, the events) reach the process's mailbox, which
the program's own loop reads; a library reading it would steal them. The shape of Wayland's
`wl_egl_window`. A window resized between two frames gives the next frame its new size.
`tools/mesa-exos/prova-finestra.sh [32]` opens a window with the protocol (as Firefox's widget
does), draws 60 frames, changes the size, and photographs the screen with ExWin on: 8/8 and
the triangle in the window.

Two faults of the cross toolchain found on the way, both in `tools/gcc-exos/specs-condivise.sh`
(run it again on a toolchain built before 7 November 2026): ld looked for the DT_NEEDED of a
shared object in its own SEARCH_DIR, which is the directory where the toolchain was built (on
another machine): "libz.so.1 ... not found" and every symbol of it undefined. And at 32 bit,
with no sysroot, ld took the host's `/lib32/libstdc++.so.6` (glibc's) through the host's
`/etc/ld.so.conf`: "undefined reference to `_Unwind_Resume@GCC_3.0`". The specs now give ld
`-rpath-link` and `--sysroot` on the toolchain's own target directory. And in
`tools/librerie-exos/comune.sh` the 32-bit `__stack_chk_fail_local` for shared objects is weak:
meson passes it to every link, executables too, where libc.a has it already.

### Fewer FLUSH: the journal does not commit at every operation (kernel 0.307)

ext3 and ext4 commit at `fsync`, `sync` and unmount, when the journal is half
full, after 5 seconds, and at once only if the operation freed blocks. Each
operation used to cost three FLUSH: Firefox at its first start on the laptop goes
from 6605 to 1866 FLUSH. A hard stop loses up to 5 seconds of operations without
`fsync`, as on Linux; the volume stays consistent. Test:
`tools/prova_giornale_tempo.sh`. `/proc/interrupts` says how many times each line
reached its driver.

### Disk read cache (kernel 0.304)

The disks' read cache keeps pages of 4 KB of file data and metadata in RAM, up
to `cachedisco` MB in `kernel.cfg` (by default 1/8 of the RAM, 0 turns it off).
It always writes to the disk too, so a hard stop loses nothing more than before.
Under 1/8 of free RAM it stops growing, and whoever runs out of pages takes them
back before the swap is touched. Test: `tools/prova_cache.sh`.

### Disk counters (kernel 0.303, disk 0.003, /proc/disco)

`disk -stat` says what each disk has done since the start: commands, KB, times, FLUSH, what came from memory and how long the disk lock was waited for. `disk -stat 5` repeats it every 5 seconds, as differences, with the busy percentage. They exist to measure the cache before it is written.

### reboot, halt and poweroff unmount the volumes (kernel 0.302) — tested in QEMU at 32 and 64 bit

Up to 0.301 the three commands synced and set the "clean" mark, but did not unmount: on ext3 and ext4 the journal stayed open and the next start said `not unmounted cleanly and its journal is not replayed`. Now every volume is really unmounted, `/` last, and the screen says `Smonto / (hd0p1)... ok`. A volume that cannot be unmounted is closed anyway: journal shut, no writes afterwards, and `ancora in uso` on the screen. After the 30 seconds of SIGTERM, what has not ended gets SIGKILL. `sleep` can be interrupted: `kill -9` on a sleeping program used to have no effect until it woke. Test: `tools/prova_smonta.sh`.

### A stale module no longer locks the disk; netupdate retries (kernel 0.293, netupdate 0.038, install 0.011, hwconfig 0.009, nv50.drv 0.009) — tested in QEMU, to be tested on real hardware

A laptop installed from an older CD and updated with netupdate came back with **the whole disk read-only**: `mount` said so, even for root. It was not the permissions. Writing ext2/3/4 lives in `/dev/ext4.mod`, the kernel loads it only if it was built for that same kernel, and netupdate had replaced everything but that file: the old and the new one were both 40920 bytes, and the register was written trusting the size. Fixed:

- **64-bit ISO on a CPU without long mode: it now says so on screen.** The screen used to stay black with the message on the serial port only: it happens in VirtualBox with a 32-bit VM type. Fix: type Other/Unknown (64-bit) with VT-x/AMD-V enabled.
- **`install` no longer copies what it finds, it follows a catalogue (install 0.012).** The system directories, with their attributes, are a list inside `install`: /rdboot, /proc, /cdrom and any other unit are never copied, from any medium. Nothing from the medium reaches the disk but file contents: at the end `install` sets owner and modes of the whole system, and /tmp is created 1777. `/dev/ext4.mod` is written last and taken from /rdboot, so it always matches the kernel being installed: a mismatch is what sends the disk read-only. A new system directory must be added to the catalogue.
- **The kernel** takes `/rdboot/dev/ext4.mod` when the disk's module is refused, not only when it is missing.
- **netupdate** writes a hash in the register only after reading the file, and always checks the essential files on the disk; a register that lies repairs itself. The first `-check` without a register rereads every file and can take minutes.
- **netupdate** keeps the files that did not arrive in a queue, lists them at the end and asks whether to retry (with `-yes`, one round by itself).
- **install** no longer copies `/rdboot` and `/proc`: they exist only in memory.
- **`nv50.drv -i`** answers `hwconfig -d`, which never copied it before, and **hwconfig** writes its block in `/boot/avvio.sh`.

**If your disk is read-only**, as root:

```
dmesg | grep MODULO                      # the reason
modulo carica /rdboot/dev/ext4.mod       # writable again, at once
cp /rdboot/dev/ext4.mod /dev/ext4.mod    # puts the disk's copy right
netupdate -check -yes                    # brings the rest in line
```

From 0.293 only the last line is needed. If netupdate says there is nothing to do while a file is old: `delete /boot/netupdate.reg`, then `netupdate -check -yes`. All of this is in `help problemi`, on the machine itself.

### ext3 and ext4 in the tools too (kernel 0.292, mkfs 0.002, chkdsk 0.003) — tested in QEMU, to be tested on real hardware

The kernel read and wrote ext3 and ext4 already; the tools did not know them. Now:

- `mkfs -t ext3` and `mkfs -t ext4`. Blocks of 4 KB from 512 MB up, inodes of 256 bytes, a
  jbd2 journal; ext4 has extents and metadata_csum. `-L ext4` without `-t` is a label and
  not a filesystem: `mkfs` now says so before asking for confirmation.
- `chkdsk` checks and repairs all three: it replays the journal with `-r`, walks extents,
  reads descriptors of any size, flex_bg, groups left uninitialized and quota and orphan
  files, verifies and rewrites the checksums. Read-only with the reason printed: inline
  data, meta_bg, xattrs in inodes, an external journal, a non-empty orphan file. bigalloc
  is refused. A bad block inside an extent is reported, not moved.
- Three old `chkdsk` bugs, also on ext2: a directory stopped at its twelfth block, so with
  `-r` the blocks of the files beyond it could be declared free; short symbolic links and
  devices were read as block pointers; extended attribute blocks were not counted.
- `disk`, `mount`, `hwconfig`, `toolinst` and `/proc/mounts` name ext2, ext3 and ext4;
  `toolinst` accepts them, `fdisk` suggests them, `cdinstall` asks which one to use (ext2
  stays the default).
- An ext4 system disk is now marked "in use" like ext2 and ext3, with the superblock's
  checksum rewritten: before, after a crash it was never checked.

`tools/prova_extfs.sh` (make, write, check, damage and repair, Linux's `e2fsck` as judge) and
`tools/prova_sistema.sh` with `EXOS_FS=ext3` and `ext4` pass at 32 and 64 bit.

### Real file locks (kernel 0.291) — tested in QEMU, Firefox still to be relinked

Until now `fcntl` locks and `flock` excluded nobody: `F_GETLK` always said "free" and
`F_SETLK` always said "taken". Now `F_GETLK`, `F_SETLK` and `F_SETLKW` are real: per
process and per byte range, advisory as in POSIX, and they go away when the process closes
any descriptor of the file or ends. `flock` sits on them, for the whole file and per
process. There is no `EDEADLK`: two programs waiting for each other wait until a signal.
Statically linked programs get the locks only when relinked with the new `libc.a`.
`tools/prova_lucchetti.sh` passes at 32 and 64 bit, also with `_FILE_OFFSET_BITS=64`.
Before this change, the same test showed a second process taking a lock already held.

### The clock comes from the network at every boot (date 0.003) — tested in QEMU

A machine with a dead CMOS battery restarts from the date of its BIOS: on the laptop
2007-09-01, so files were dated 2007 and Firefox showed "Warning: Security Risk" until
someone set the clock. `/boot/avvio.sh` now runs `date -auto &` after `dhcp`: the same
as `date -ntp`, in silence and in the background, so that no network does not hold up
the boot. hwconfig writes the line on new installations; on a system already installed
`date -install` adds it and `date -remove` removes it. The zone is `/boot/fuso.cfg`
(`date -fuso:`, default +1 with EU summer time).

### Deleting a folder no longer stops at the first error (filemgr 0.015) — tested in QEMU

The file manager stopped at the first thing it could not remove and left every entry
after it, with a warning only in the status bar. That is how a Firefox profile deleted
while Firefox was alive ended up half deleted. Now it removes everything it can and a
window says how many entries were removed, how many remain and the first one left, with
the hint that a program may be using it. A file deleted while open stays in its folder
as `~EXV0001.DEL` until it is closed, and is not counted as removed. Moving a folder
across disks stops in the same way when the source cannot be removed in full.
`tools/prova_filemgr.sh` has the new case at 32 and 64 bit.

### /proc in the base system (kernel 0.290, /bin/readlink) — tested in QEMU

`/proc` is mounted by itself at boot and cannot be unmounted. It is not a folder on
the disk: a read-only filesystem whose files are written at each read, from the
kernel's tables, in the format of Linux, because the programs reading them parse that
text. There is no buffer and no limit: only the window asked for is copied.

`/proc/meminfo`, `cpuinfo`, `stat`, `uptime`, `mounts`, `version`, `/proc/self` and
`/proc/<pid>/` with `stat` (the 52 fields), `status`, `cmdline`, `exe`, `cwd`, `limits`,
`fd/N` and `task/<tid>/stat`, the CPU counter of each thread. The list comes from what
the ported programs really ask for: Firefox `self/exe`, `status`, `fd/N`, MariaDB
`self/limits`, `self/cwd`, gcc `self/exe`. Data of a process is readable only by its
user and root; the environment is deliberately not there.

EX-OS has no symlinks, so `exe`, `cwd` and `fd/N` are small files holding their target
and `readlink()` reads them. Not there yet: memory per process (`vsize`, `rss` are 0),
the split between user and system time (all in `utime`), the file behind `fd/N`.

`tools/prova_proc.sh`: all of it at 32 and 64 bit. **To be tested** on the laptop:
`task/` with Firefox's threads.

### grep (/bin/grep) — tested

`grep [-EFGivcnlLoqsHhrwxa] [-e MODEL]... [MODEL] [FILE...]`, from a file, a folder
with `-r` or a pipe. The libc has no regular expressions, so they are in the program:
basic and extended, classes, `{m,n}`, run as a set of states, so a pattern can never
blow up on a long line. No limit on the length of a line. Same output as GNU grep in
1463 cases out of 1472 on Linux (the other 9 are `-F -E` together, which GNU refuses);
counts checked inside EX-OS at 32 and 64 bit by `tools/prova_grep.sh`.

### Third-party sources against the official ones (tools/aggiorna-sorgenti.sh) — tested without a new version

`tools/aggiorna-sorgenti.sh` compares the 17 libraries of `tools/sorgenti-terzi.txt`
with the tags of their repositories. `-scarica NOME` takes the official archive,
not the tag, and keeps it only if the signature is good with the keys already
next to it; `-prova NOME` applies the EX-OS patches to a copy; `-applica NOME`
changes `VER=` only after both. It does not compile: the proof stays the build
at 32 and 64 bit and the tests in QEMU. Tried on Apache and APR at their current
version, with a corrupted archive refused. Firefox has its own, `tools/exilla/sorgenti.sh`
(below); gcc, binutils and Rust are not covered.

### The Firefox sources from the latest release (tools/exilla/sorgenti.sh) — tested on Firefox 160.0.1

`tools/exilla/sorgenti.sh` does for Firefox (and, voce 103, Thunderbird) what
`tools/aggiorna-sorgenti.sh` does for the libraries: with no argument it says our version
and Mozilla's (release, ESR, beta, from product-details.mozilla.org); `-scarica` takes
`firefox-VER.source.tar.xz` from archive.mozilla.org, checks its signature with Mozilla's
key and the sha512 with `SHA512SUMS`; `-prova` applies the Exilla patches in order on a copy
in `cross_build/aggiorna` and keeps aside the originals of the files they touch, for
`patch-crea.sh`; `-applica` refuses while a `.rej` is left, moves the old tree out of MEGA
(not deleted) and puts the copy in its place.
- **The key is pinned** in `tools/exilla/mozilla-chiave.txt` (Mozilla Software Releases,
  `14F2 6682 … D98F 0353`, checked against Mozilla's published one; its subkey of August
  2026 is the one after the rotation): a different key stops the download.
- **A `.cargo-checksum.json` is not patched**, it is recomputed for the crates we touch: its
  sums belong to one version of the crate.
- **Found doing it:** three Exilla files of ours (`widget/exos/ExosPosta.cpp`, `ExosPosta.h`,
  `nsWindow.h`) had as "original" an earlier version of ours, so their patches held only the
  last change and a clean tree could not be rebuilt from `tools/exilla/patch`. Now they are
  whole files, like the other new ones.
- **Tried on 160.0.1** (our tree is the 158.0a1 nightly): signature and sha512 good, 340
  patches exact, 42 shifted, 3 refused and adapted by hand (two because Mozilla changed the
  lines, one no longer needed: abseil turns on mmap by itself when `<sys/mman.h>` exists).
  The copy is ready; the switch (`-applica`), the build at 32 and 64 bit and the Exilla tests
  are still to be done.

### The Stamp key saves the screen to a PNG (kbd.drv 0.008, wserver 0.015, pm 0.026, /bin/cattura) — tested in QEMU

**Stamp** saves what is on screen to `$HOME/Images/schermata-AAAAMMGG-HHMMSS.png`
and **Alt+Stamp** only the window with the focus. The same work from a shell,
telnet included: `cattura [-f] [file.png]`, which prints the name and the size.
It works from any graphics mode and depth, and the pointer is in the picture.
With a text console on screen the picture is the desktop as it was left, and
`cattura` says so; without ExWin it says graphics are not running.

wserver only copies the pixels into a zone created by the client (messages
`WIN_MSG_FOTO` and `WIN_MSG_FOTATA`): the PNG is compressed by `cattura`, so the
mouse and the windows do not stop meanwhile. The zone's name comes from the pid
of the sender, not from the message, or a client could have the server write
over another window. A press with the picture of the last one still in progress
is ignored; a picture that was not saved opens a dialog, a saved one is silent.

To take the pictures off the machine, Apache has `http://address/schermate/`, an
alias on `/root/Images` reachable from private addresses only, since a picture
of the desktop shows whatever was open. Only root's folder: the configuration
reaches an installed Apache with the next package.

`tools/prova_cattura.sh` (32 and 64 bit, at 800x600: QEMU did not reach 1366x768,
so the size of the laptop is **to be tested** there): the Stamp file
identical pixel by pixel to QEMU's own screen dump, Alt+Stamp and `-f` smaller
than the screen, from the console, without graphics. `tools/png_confronta.py`
decodes a PNG without ImageMagick.

### Network rings sized from the RAM on every driver (e1000.drv 0.005, nforce.drv 0.015, rtl8169.drv 0.004, pcnet.drv 0.004, sis900.drv 0.020, ne2k.drv 0.004, ar5k.drv 0.004) — e1000, pcnet and ne2k tested in QEMU; nforce, rtl8169, sis900 and ar5k **to be tested**

What the e1000 had since 0.287 now holds for all: no fixed ring sizes. The
order is the driver's `-rx N` / `-tx N`, then `netrx` and `nettx` of
`kernel.cfg`, then the RAM (one receive descriptor per MB and a quarter of
that for sending), always within what the card allows; the table is in
`/boot/kernel.txt`. The queue towards `ip.drv` is the same for all drivers,
ne2k included: it starts at 64 places and grows up to four rings.

- **Tried:** `tools/prova_schede_rete.sh` downloads 16 MB on every card QEMU
  emulates and checks sha256, at 32 and 64 bit. e1000 5-6 s, pcnet 5-8 s, ne2k
  about 225 s (as before: the limit is the card's 16 KB).
- **Not tried:** nforce, rtl8169, sis900 and ar5k are only compiled, QEMU has
  no such cards.
- **The drop to ~90 requests per second is gone:** with 2 GB and 2048 clients,
  125-127 requests per second with 256 and with 2040 descriptors alike, and no
  frames lost by the card.

### A new keyboard in ExWin: accented letters, presses and releases (kbd.drv 0.007, wserver 0.014, exwin.so 0.021) — tested in QEMU

Until yesterday **text boxes and text areas took ASCII only**: an «è» typed in
the editor did not go in. And graphical programs only knew which key had been
pressed, never when it was let go. This is point 2 of voce 42, the step before
SDL and GTK.

- **Accented letters can be typed** in boxes and areas, and are saved as
  **UTF-8**, the encoding of Linux and of the web. Backspace, Delete and the
  arrows move by a whole letter, even a two-byte one. Old files with the
  console's accented letters (CP437) read as before. The text console stays
  CP437, which is what the VGA can draw.
- **The euro and § can be typed**: AltGr+E for the euro (Italian, French,
  German, Spanish; AltGr+4 on the British layout), Shift+ù for § on the
  Italian keyboard. The keymaps are Unicode (they were CP437, which has no
  euro) and the system font has a euro glyph. In the text console the euro
  types nothing, because the VGA cannot draw it.
- **kbd.drv 0.007**: whoever asks gets a long event, with press or release,
  repeat, the character as Unicode, the physical key and all the modifiers
  (AltGr, the Windows key, Caps Lock and Num Lock too). Whoever asks the old
  way gets keys as before. The **right Ctrl** works (it used to be ignored);
  **Num Lock** lights its LED and makes the keypad type digits; Pause is no
  longer read as a Ctrl; holding Caps Lock no longer makes it blink.
- **wserver 0.014**: presses and releases go only to the windows that ask for
  them (`WIN_MSG_TASTI`); the keys the server keeps for itself
  (Ctrl+Alt+Del, the Windows key, Alt+F10) do not reach programs, and neither
  do their releases.
- **exwin.so 0.021**: `ex_track_keys`, the messages `EXM_KEY_DOWN` and
  `EXM_KEY_UP`, and `ex_key_info` for the character, the physical key and the
  modifiers. `EXM_KEY` is unchanged; the euro comes as `KBD_K_UNICODE`.
- The test is `tools/prova_tasti.sh` (with `finestreprova -t`), on the Italian
  keyboard: «aèù€§» in the box, the arrow jumping over the «è» in the area,
  the releases, Shift alone, the right Ctrl. All fine at 32 and 64 bit.
- The tests that click on the desktop and in the file manager find the
  entries **by name** in the screen's pixels (`tools/trova_testo.py`, the
  `punta:` step of `tools/qemu_drive.py`) instead of at fixed positions.

### ExWin without fixed ceilings: windows, list, objects (kernel 0.289, wserver 0.013, exwin.so 0.020) — tested in QEMU

Until yesterday ExWin had **16 windows**: the seventeenth was refused, and the
taskbar saw sixteen at most. Now the windows, the taskbar list, the titles and
the toolkit objects grow with what is asked, up to the memory there is. Tested
with 200 windows opened and closed in a row, at 32 and 64 bit
(`tools/prova_finestre.sh <dir> 200`).

- **Kernel 0.289**: the shared-memory zones (one per window) no longer have
  the ceilings of 20 per process and 24 in all; the tables double when full,
  under a lock (there is SMP).
- **wserver 0.013**: the window table and each window's event queue double;
  titles are as long as they are (48 bytes before), cut on the title bar
  before the buttons. The list for the taskbar goes **in pieces** of 16
  (`WIN_MSG_ELENCATA`, then `WIN_MSG_ELENCO_SEGUE`).
- **Several programs can follow the list**: before, only the last one that
  asked, and a program following it for itself took it away from the taskbar,
  which froze. And the server no longer waits on a follower's mailbox: with a
  program closing 40 windows in a row the server stood still ten seconds per
  piece, screen included. Now a full mailbox means trying again at the next
  loop, from the piece that did not go.
- **exwin.so 0.020**: no more 192 objects per program, nor 4 terminals,
  4 lists, 2 text areas, 6 item controls, 2 menus, 16 watched descriptors:
  each starts from those slots and doubles. And inside the controls:
  - a text area no longer stops at 512 lines of 200 columns (3000 of 240
    for code): it doubles its lines when full and its columns when a line
    does not fit;
  - a list no longer stops at 65536 rows of 63 characters, and draws only
    what fits in the control;
  - a text box holds what is typed (1023 characters before);
  - combos and tabs, more than 32 entries; menus, more than 6 titles, 16
    entries per drop-down and 4 side drop-downs; the right-click menu, more
    than 16 entries; open fonts (96), font files (24), icons (32).
- **filemgr 0.014**: a folder with more than 512 files is shown whole (the
  first 512 before, with no warning), the file clipboard does not stop at
  64, and sorting is a heapsort, since with thousands of files the old one
  (n²) got slow.
- The test `finestreprova -c` fills the controls past the old ceilings: a
  combo of 100 entries, a menu of 10×40 with 8 side drop-downs, 5000 lines of
  600, 4000 of 300 in code, a text box of 5000 characters, a list of 70000
  rows of 150. All fine at 32 and 64 bit.
- `pm` 0.025 (the taskbar) and `attesa` 0.006 read the list with no fixed
  number; `finestreprova` is the test program.

### PHP 8.5 with PDO inside Apache, and 2048 clients for 10 minutes (kernel 0.286)

PHP 8.5.12 runs in EX-OS, on the command line (`/exos/php/bin/php`) and
**inside Apache**: `mod_php` is compiled into `httpd`, because modules are
not loaded into a running program. It is the thread-safe build (ZTS), the
one that goes with the worker MPM; databases are opened with **PDO**
(`pdo_mysql`) or `mysqli`, both on `mysqlnd`, the client written inside PHP.

The sources come from the **GitHub clone** (`php-src`, branch `exos-8.5.12`
from the release tag), as for Apache and MariaDB: every update brings its
sources along. The clone was checked against `php-8.5.12.tar.xz` from
php.net (GPG signature of the release manager): the same files, the archive
only adds the 28 generated ones. A clone needs `bison` and `re2c`; re2c 4.6
was also built from its GitHub clone.

What it asked for, to get in:

- **the libc**: `creat`, `scandir` and `alphasort`, `getdtablesize`; and
  `mkstemp` now returns `open`'s real error (it always said EEXIST: opcache
  wrote "lock file in /tmp: exists" for a `/tmp` that was not there);
- **two patches to PHP**: `st_rdev`, which EX-OS's `struct stat` has not got
  (no device files), and shutting down under `httpd -X`. On Linux the child
  shutdown and the server shutdown run in two processes; on EX-OS, which has
  no `fork`, in the same one, and the second used a TSRM already destroyed:
  `httpd -k stop` died in `ts_free_id`;
- **kernel 0.286**: FLUSH CACHE waits up to 30 s (as Linux's libata). With
  the 5 s of any command, a flush with a lot to write timed out, `fsync`
  said EIO and MariaDB's bootstrap stopped;
- **`/exos/php/tmp`**: EX-OS has no `/tmp`, and without that directory
  opcache does not start, and Apache with it.

**The test** (`tools/stress/stress_httpd.sh`, QEMU 64 bit with KVM, 1 CPU,
2 GB): MariaDB and Apache with PHP in the same EX-OS, a page that with PDO
and prepared statements reads (GET: one row by key, 20 rows by group) and
writes (POST: insert or update, change a value, a transaction of three
statements). 2048 clients from Linux, each with a new connection for every
request, a 60 s ramp and then 10 minutes:

| | 20 clients | 2048 clients |
|---|---|---|
| good requests per second | 145 | 150 at the start, 95 at the end (118 on average) |
| median answer (p50) | 131 ms | 1.8-3 s |
| p95 | 312 ms | 5-34 s |
| errors | 0 of 5140 | 16,783 of 102,067 (16,757 without an answer in 60 s) |

All 2048 clients stayed connected the whole time. No fault, memory flat
(480 MB in use with 310 processes and threads), and at the end Apache and
MariaDB shut down cleanly, with code 0. What the table says is that **the
server answers about 150 requests a second, with 20 clients as with 2048**:
with 2048 each waits its turn, and those left queuing for more than a minute
the client counts as errors.

! **The test found two bottlenecks, and neither is PHP.** The first is the
  host's: QEMU's "user" network accepts the forwarded port with a tiny queue,
  and with a new connection for every request it overflowed 128 thousand
  times. The second is EX-OS's: the e1000 card's receive ring has **96 fixed
  places**, and under the burst of 2048 clients the driver did not empty it
  fast enough (858 thousand frames lost). Queued, voce 39.

### A real fsync, and on a par with Linux (kernel 0.284-0.285)

`fsync()` did nothing: the libc answered 0 at once, because EX-OS's file
systems write at every `write` and nothing was believed to be pending. The
write reaches the disk's cache, though, not the medium (and on FAT not even
that: `fat.c`'s cache waits for `fat_sync`). An InnoDB commit confirmed to
the client could vanish in a power cut.

- **kernel 0.284, `SYS_FSYNC` (258):** the file's volume writes out what it
  keeps (FAT's cache, ext2/ext3's reserved blocks and journal) and the disk
  gets FLUSH CACHE. The whole volume is flushed, not only the file: the
  disk's cache does not know what a file is. `fdatasync` is there too and
  does the same. With an older kernel the libc behaves as before.
- **checked from outside:** with QEMU's trace (`ide_bus_exec_cmd`), 30 s of
  MariaDB with 4 clients send the disk 17,927 FLUSH CACHE EXT; none before.

The comparison (voce 34 of the queue): 10 minutes, 512 clients with no
pause, the same generator, the same `my.cnf` options, the same virtual
machine (QEMU 64 bit with KVM, one CPU, 2 GB, IDE disk, e1000 on QEMU's
user network), the disk images on the same host disk; InnoDB writes to the
disk at every commit on both (`innodb_flush_log_at_trx_commit = 1`):

| 512 clients, 10 minutes | Linux (Debian 13) | EX-OS 0.284 | EX-OS 0.285 |
|---|---|---|---|
| statements/s | 1764 | 343 | **1940** |
| p50 | 220 ms | 1.25-1.48 s | 220 ms |
| p95 | 440-880 ms | 3-5 s | 440-740 ms |
| errors | 1 | 35 (InnoDB deadlocks) | 4 |
| failed connections | 1 | 5 | 5 |

The failed connections are handshakes that timed out during the ramp,
when 512 clients arrive within 25 seconds; all of them reconnected.

Still different: ext4 against ext2, qcow2 against raw, Debian's MariaDB
11.8.6 against 11.8.9. No packet lost by EX-OS.

! **THE MEASUREMENTS IN THE SECTIONS BELOW (2109/s, the 8 hours at 1011/s)
  ARE WITHOUT FSYNC**: the disk was never flushed.

With 0.284 EX-OS was five times slower than Linux on the same work, and
there were two causes, fixed in **kernel 0.285**:

- **the flush with the VFS lock held.** While the disk emptied its cache no
  other thread could open, read or write a file: with MariaDB that means
  every thread, at every commit. Now `fsync` on ext2 does only the file
  system's part under the lock (reserved blocks, the journal) and flushes
  the disk after giving it back.
- **the disk driver spun.** It waits for the end of a command by reading
  the status register (no IRQ 14, for the reasons written in `ata.c`), and
  on one CPU that wait was time taken from everyone. Now, after a few
  readings, it yields the CPU to the other threads and looks again later;
  the disk lock stays its own, and the deadlines are in ticks as before.

Together they are enough: the commits of many transactions now share one
flush (InnoDB's group commit), because the other threads work while the
disk flushes. The disk still gets its FLUSH CACHE commands (17,660 in 30 s
with 4 clients, as with 0.284): commits are just as durable.

Who prefers speed and accepts losing at most the last second of
transactions puts `innodb_flush_log_at_trx_commit = 2` in `[mysqld]`
(manual 4.10).

### No fixed ceilings, and Apache 2.4 (kernel 0.281-0.283, ip.drv 0.017-0.019)

The user's rule: processes, threads, applications and connections are
limited only by the configuration of each server and by the hardware, never
by a number written in the code. What changed:

- **descriptors (kernel 0.281):** a program's table is no longer 128 slots
  in the PCB but blocks of 128 added when needed. The ceiling is
  `RLIMIT_NOFILE`: `fdmax` in `kernel.cfg`, or one per 2 KB of RAM (262144
  with 512 MB), and `setrlimit` lowers it for one program. Sockets, epoll
  sets and shared-memory zones take their numbers from the kernel like
  files; `select` accepts descriptors up to the program's limit.
- **processes and threads (kernel 0.282):** `MAX_PROCESSES` (192 in the
  whole system) and `FILO_MAX` (128 threads per program) are gone. PCBs live
  in blocks added when needed; thread stacks past the 127 reserved slots
  move down towards the heap. `procmax` in `kernel.cfg` sets a lower ceiling
  for a server. **Today's real ceiling is the kernel zone:** every process
  and thread has a 128 KB kernel stack in the first 64 MB, so about 400-450
  in the whole system whatever the RAM (item 35 of the queue).
- **open files, pipes, terminals, poll (kernel 0.282):** the system tables
  of 256 open files, 16 pipes and 4 pseudo-terminals grow on demand; the
  kernel's `poll` takes more than 16 entries.
- **libc:** the tables of threads (128) and of `errno` (64) become chains
  of blocks.
- **textline 0.003:** the file lives in allocated memory, line by line; it
  was 512 lines of 128 characters, and `textline file -v` stopped at line
  512 without a word (`/boot/kernel.txt` has 527: prova_telnet saw the
  last line missing).
- **ip.drv 0.017:** the TCP table grows up to `tcpmax` in `kernel.cfg`, or
  one connection per 32 KB of RAM; `ip.drv -t N` for one boot. **ip.drv
  0.018:** `shutdown(SHUT_WR)` (the half close: stop writing, keep
  reading), and the FIN leaves after the data still queued (before, a
  `close` right after a `write` could lose the tail of the data).

**Apache httpd 2.4.69** (with APR 1.7.6, APR-util 1.6.5, Expat 2.9.0;
`tools/httpd-exos/costruisci.sh 32|64`, group `[apache]` of the tools ISO
and of netinst, in `/exos/apache2`): worker MPM in a single process with
256 threads (`httpd -X`), all modules static, mod_ssl with OpenSSL 4.1, CGI
through `spawn_ex` (EX-OS has no `fork`: item 33 of the queue).
`tools/prova_httpd.sh` tests it in QEMU, at 32 and 64 bit: a page, a CGI
with GET and with POST, a 404, `ab` inside EX-OS and from the host. The
half close took every request from 2 s (Apache waited for the client to
close) to a few milliseconds:

| | before ip.drv 0.018 | after, 32 bit | after, 64 bit |
|---|---|---|---|
| `ab` inside EX-OS, 20 at a time | 8 requests/s | 240/s | 216/s |
| `ab` from the host, 50 at a time | 24/s | 245/s | 234/s |

Making Apache stop cleanly (`httpd -k stop`, exit code 0 at 32 and 64 bit)
took two patches and three fixes outside Apache:

- **The worker listener.** Apache wakes it at shutdown with `pthread_kill`,
  but on EX-OS a signal does not interrupt `accept` or `poll` (item 37 of
  the queue): Apache gave up waiting after 5 s and exited with the listener
  still alive, which then crashed on the freed scoreboard.
  `patch/worker-ascolto.diff` polls every 100 ms and looks at
  `listener_may_exit`, like MariaDB's listener; `patch/worker-uscita.diff`
  destroys `pruntime` before `exit` (the recycled pools were destroyed
  twice: glibc forgives it, the EX-OS malloc does not).
- **Kernel 0.283, a leak of every CGI.** `spawn` gives the child the
  parent's descriptors 0, 1 and 2, then applies the redirections asked for
  over them, and the inherited reference was never given back: each CGI left
  one reference on `logs/error_log`, and after the stop the disk would not
  unmount. `umount` now says which file keeps a disk busy.
- **ip.drv 0.019:** the other side's FIN arriving before ours was
  acknowledged (CLOSING) killed the connection, and our FIN and the queued
  data were no longer retransmitted.
- **Kernel 0.283:** a program that faults prints the addresses of its
  segments found on its stack (`PF:   sulla pila:`, for `addr2line`); that
  is how the listener was found.

The test from the host goes through QEMU's user network, which accepts the
forwarded port on a Linux socket with a tiny backlog: with 50 clients at a
time the host's queue overflows (`ListenOverflows`, 14-16 times per run),
the host drops SYNs and the client retries after 1, 3, 7, 15 s. A capture at
the e1000 showed that the requests that took 20 s, or never finished,
never reached EX-OS. `prova_httpd.sh` now waits up to 120 s and prints the
overflows next to the result.

New tests: `tools/prova_fd.sh` (2000 epoll connections, descriptors up to
4005, `select` past 2048), `tools/prova_moltifili.sh` (386 threads alive
together in one program at 32 bit, 354 at 64, then a clean EAGAIN). Manual
[4.11, the Apache web server](installazione/04-dopo-installazione.md).

### 1024 connections to MariaDB: epoll, a pool of threads, a fair mailbox (kernel 0.280, ip.drv 0.016)

The user asked for a stress test: 1024 clients writing, reading and updating
for 8 hours, measuring speed, load, tolerance and leaks
(a local script, kept out of the repository; clients from Linux over the network,
EX-OS 64 bit in QEMU). The first run stopped at about 20 clients; what it
took to reach 1024:

- **kernel 0.280, a line in front of a full mailbox.** A mailbox holds four
  messages; a sender that found it full retried every 5 ms, and under load
  the fastest threads always got in while others (`ipcfg`) waited 10 s and
  gave up. Now the senders queue in the kernel and are served in order.
- **ip.drv 0.016:** 4096 TCP connections (they were 24) with a hash table;
  a program holds 1024 sockets (they were 64); the 63 KB receive buffer of a
  reused slot was lost (a leak); **epoll and poll live in the stack**, which
  wakes the waiting program itself when a connection is ready.
- **libc:** `<sys/epoll.h>` (`epoll_create1`, `epoll_ctl`, `epoll_wait`,
  `epoll_pwait`, TCP sockets only), `poll` in one message to the stack,
  `FD_SETSIZE` 2048, `RLIMIT_NOFILE` 4096, `shutdown(SHUT_RDWR)` keeps the
  connection in its epoll set and reports the end as Linux does, `strerror`
  knows every network error (it said only «errore»).
- **MariaDB with its pool of threads** (`thread_handling=pool-of-threads`,
  `patch/server-threadpool-epoll.diff`): one thread per connection would
  want a 128 KB kernel stack each in the 64 MB kernel band, and EX-OS had
  192 places for processes and threads (until kernel 0.281). A few dozen threads now serve every
  connection. `mariadb-svc` 0.003 writes `max_connections = 1024` and the
  pool in `/etc/my.cnf` (manual 4.10).
- **e1000:** the receive ring went from 32 to 96 descriptors and the queue
  towards ip.drv from 64 to 256 frames: with a thousand connections the ring
  overflowed and each lost frame stalled a connection for up to 22 s.
- `ipcfg -tcp` lists the TCP connections; `memlog` (inside EX-OS) logs
  memory, threads, the TCP table and where packets get lost.

Measured (QEMU 64 bit with KVM, statements of every kind, TLS; up to
kernel 0.283, when `fsync` did not flush the disk: see the kernel 0.284
section):

| clients | pause | statements/s | p50 | p95 |
|---|---|---|---|---|
| 64 | none | 2109 | 23 ms | 93 ms |
| 1024 | 1 s | 870 | 5.5 ms | 20 ms |
| 1022, 8 hours | 1 s | 1011 | 5.8 ms | 23 ms |

Without KVM the ceiling is the emulated CPU (about 400/s whatever the
number of clients). 1024 clients with no pause at all are more than the
machine can serve: answers pass 30 s, the clients reconnect with a TLS
handshake each, and the server falls behind (that is the tolerance limit,
not a crash).

The 8-hour run (1022 clients, because each program has 1024 sockets and
the listener and the status monitor take two): 29.1 million statements, 5
errors (all InnoDB deadlocks between concurrent transactions, which the
client is meant to retry), no reconnection, no refused or dropped
connection, no packet lost by the card or by ip.drv, a clean shutdown
("Shutdown complete"). The speed and the p95 of the first and last quarter
are the same (1012/s and 1013/s, 23 ms). MariaDB's `Memory_used` stays at
840 MB for the whole run; EX-OS's free memory drops by about 1 MB per hour
while the tables grow and comes back entirely when mariadbd exits: no
leak in the system. One slowdown of about two minutes (p95 2.5 s, worst
answer 9.8 s, at hour 4.3) left no trace on the server side; its cause is
still to be found. The comparison with Linux on the same hardware (voce
34) is in the kernel 0.284 section: with the same work on the disk EX-OS is
slower.

### MariaDB 11.8 LTS runs in EX-OS (0.279)

**tested at 32 and 64 bit in QEMU** (`tools/prova_mariadb.sh`): `mariadbd
--bootstrap` makes the system tables, the server starts and listens on
`127.0.0.1:3306`, the `mariadb` client creates an InnoDB table, puts three
rows in, rolls a delete back, and `mariadb-admin shutdown` stops the server
cleanly; Linux finds `ibdata1` and the table's `.ibd` on the disk afterwards.

MariaDB **11.8.9**, the latest release of the stable long-term branch (the
official archive, GPG signature checked, in `cross_build/terze-parti/mariadb`),
built by `tools/mariadb-exos/costruisci.sh` on the real EX-OS libraries:
ncurses, zlib, bzip2, xz, lz4, zstd, PCRE2, fmt and OpenSSL 4.1.0. Everything
is static (`mariadbd` is 27 MB stripped); the server listens on TCP only,
because EX-OS has no AF_UNIX sockets. `innodb_buffer_pool_size_max` must be
given: by default InnoDB reserves 8 TB of addresses at 64 bit, and an EX-OS
program has 3 GB. Group `[mariadb]` of the tools ISO and netinst: the server
in `/exos/mariadb`, the clients and `mariadb-svc` in `/exos/bin`, the
sources. The tools ISO is a DVD now (about 500 MB per architecture for
MariaDB alone).

**The connectors, also on their own:** the catalogue has two entries.
`netupdate -install:mariadb` brings the server and the connectors;
`netupdate -install:mariadb-connector` only the connectors, for programs that
talk to a MariaDB or MySQL server: **Connector/C 3.4.11** (`<mysql.h>`,
`libmariadbclient.a`), **Connector/C++ 1.1.9** (`<conncpp.hpp>`,
`libmariadbcpp.a`, built on the system Connector/C), **`mariadb.bi`** for
FreeBASIC and the Rust crate **`mariadb`** (one file, no dependencies, because
EX-OS has `rustc` but not `cargo`). `tools/prova_mariadb.sh` runs one program
per language against the server inside EX-OS (FreeBASIC at 32 bit).

**The service:** `mariadb-svc -install` (as root) makes the user `mysql`,
`/etc/my.cnf`, the system tables in `/var/lib/mysql`, the server's TLS
certificate (once: MariaDB 11.8 would make a 4096-bit RSA key at every start,
minutes on a slow CPU), and a block in
`/boot/avvio.sh`: the server starts at every boot, before the login, and the
shutdown closes it (manual 4.10). The details are in
`tools/mariadb-exos/leggimi.md`.

What it needed in EX-OS:

- **kernel 0.279, signals.** `sigwait`, `sigtimedwait`, `sigwaitinfo`
  (`SYS_SEG_ATTENDI`) and `sigsuspend` (`SYS_SEG_SOSPENDI`). A signal with the
  default action sent to a program that blocks it now stays pending, as POSIX
  says, instead of ending the program: that is how a server blocks SIGTERM in
  every thread and waits for it in one (`tools/prova_sigwait.sh`, 32 and 64
  bit, also from another process).
- **kernel 0.279, `open` of a directory.** `open(dir, O_RDONLY)` gives a
  descriptor instead of EISDIR: `fstat`, `fsync`, `dup` and `close` work,
  `read` gives EISDIR, asking to write gives EISDIR. Aria and InnoDB open the
  data directory to make a new file durable. A directory opened with
  `O_TRUNC` used to be truncated before being refused.
- **libc:** `setgid`, `setreuid`/`setregid`, `setgroups`/`initgroups`,
  `execl`/`execlp`, `getpwent`, `getlogin`, `IN6_IS_ADDR_*`, `NI_NAMEREQD`,
  `POLLRDNORM` and its siblings, `<netinet/ip.h>`, `<netinet/in_systm.h>`,
  `<sys/poll.h>`, the BSD types (`u_char`, `uint`...); `getrlimit` says 128
  descriptors (it still said 32, from before kernel 0.232); `fscanf` left
  `feof` off at the end of a file, because its `fseek` back cleared it.
- **libc, `_FILE_OFFSET_BITS=64` on the 32-bit system.** As with glibc, a
  program compiled with it (MariaDB is) gets a 64-bit `off_t`, and `lseek`,
  `pread`, `pwrite`, `ftruncate`, `truncate`, `fseeko`/`ftello`, `mmap`,
  `stat`/`lstat`/`fstat` become their `*64` versions in `libc.a`; programs
  compiled without it do not change. The kernel still holds 2 GB per file
  on both architectures: past it the libc refuses (EFBIG, EOVERFLOW, end of
  file) instead of cutting the position. At 64 bit `lseek`, `pwrite` and
  `ftruncate` used to pass a 3 GB position to the kernel cut to 32 bits (an
  `ftruncate` to 3 GB changed the file): refused now too
  (`tools/prova_lfs.sh`, 32 and 64 bit).
- **ip.drv 0.014, 127.0.0.1 without a card.** The loopback lives in
  `ip.drv`, which used to end when it found no network card: a machine
  without a network could not reach its own server. Now it stays with
  127.0.0.1 alone; a card arriving later is taken as before.
- **kernel 0.279, shutdown.** Before power off or restart the kernel sends
  SIGTERM to every program that is not a driver and waits up to 30 s, so
  `mariadbd` closes InnoDB before the disks are synced; `setuid` changes
  every thread of the program, not only the caller (`mariadbd` drops to
  `mysql` with its threads already running). The libc's `getpwnam` &c.
  read `/boot/utenti`.

### OpenSSL 4.1.0 with sockets and threads, and 127.0.0.1

**tested at 32 and 64 bit in QEMU** (`tools/prova_openssl.sh`, with the QEMU
network): four threads hash, encrypt and make `SSL_CTX`s at once; a TLS
server and a client in one program talk over `127.0.0.1` (`SSL_set_fd` on
an accepted socket, as MariaDB does); TLS 1.3 to `www.example.com:443` on a
real socket, the certificate verified; the `openssl` program computes the
same SHA-256 as Linux, makes an Ed25519 key and a certificate that Linux's
`openssl verify` accepts, and `openssl s_client` connects and verifies.

Until now EX-OS had a snapshot of OpenSSL's development branch built with
`no-sock no-threads`: TLS only through two memory BIOs (`provatls`). MariaDB
needs sockets and locks, and the rule is the latest public release: now it
is OpenSSL **4.1.0** (23 October 2026, GPG signature checked), built by
`tools/openssl-exos/costruisci.sh` like the other libraries, with sockets,
pthreads and the `openssl` program; sources on both tools CDs, group
`[ssl]`, so in netinst too. `provatls`, `provassl` and libgit2 are rebuilt
on it (`tools/openssl-exos/prepara-openssl.sh` is gone).

What it needed elsewhere:

- **ip.drv 0.013, loopback.** A frame for this machine (127.x.x.x or its own
  address) went to the network card and was lost: no program could reach a
  server on the same machine. Now it waits in a queue inside ip.drv and
  comes back in as if it had arrived; no ARP, the source address is the
  destination itself, and 127.x.x.x from the wire is dropped.
- **libc:** `select()` sees sockets and every file (`fd_set` grew from one
  32-bit word to 1088 descriptors; a program built with the old one still
  works with the new `libc.so`, because only the words below `nfds` are
  touched); `getsockname` gives the address `bind` was given; `connect` to
  `0.0.0.0` goes to `127.0.0.1` as on Linux; `getservbyname`/`getservbyport`
  (with `mysql` 3306 in the table); `setpgid` to the process's own group.

### Seven libraries as real EX-OS libraries: zlib, bzip2, xz, lz4, zstd, PCRE2, {fmt}

**tested at 32 and 64 bit in QEMU** (`tools/prova_librerie.sh`): one
program (`tools/prove/libreprova.cpp`) packs and unpacks 64 KB with each
compressor, matches with PCRE2 (and its POSIX `regcomp`/`regexec`), formats
with fmt; then `xz`, `zstd`, `bzip2` and `lz4` compress a file inside EX-OS
that Linux unpacks, and unpack archives Linux made — compared byte by byte.

The libraries MariaDB needs, ported first and on their own because others
will need them too (the rule: every dependency becomes a real library before
the program that wants it). Each is the latest public release, its archive
checked (GPG signature, or the published sha256) and kept in
`cross_build/terze-parti/`; each has its `tools/<name>-exos/costruisci.sh`
(the shared part in `tools/librerie-exos/comune.sh`), builds at 32 and 64
bit, goes into the cross sysroots (`-lz`, `-lbz2`, `-llzma`, `-llz4`,
`-lzstd`, `-lpcre2-8`, `-lfmt`) and onto both tools CDs with its sources,
one catalogue group each (`[zlib]` `[bzip2]` `[xz]` `[lz4]` `[zstd]`
`[pcre2]` `[fmt]`), so into netinst as well:

| library | version | programs |
|---|---|---|
| zlib | 1.3.2 | |
| bzip2 | 1.0.8 | bzip2, bzip2recover |
| XZ Utils (liblzma) | 5.8.4 | xz, xzdec, lzmadec, lzmainfo |
| LZ4 | 1.10.0 | lz4 |
| Zstandard | 1.5.7 | zstd |
| PCRE2 | 10.49 (8, 16, 32 bit, POSIX) | pcre2grep, pcre2test |
| {fmt} | 12.2.0 (headers and libfmt) | |

- {fmt} 12.2.0 does not build for any 32-bit target (its own issues #4811,
  #4886): the fix merged upstream (pull request #4813) is applied until a
  release carries it;
- PCRE2 without the JIT for now (same results, interpreted);
- the libc gained `O_NOCTTY`, and `fchown` to the owner `stat` already
  reports succeeds (xz said "Cannot set the file owner").

**And a kernel fault the 64-bit xz found:** every `pthread_create` of a
64-bit program with no `__thread` variables failed (`EIO`, "non riesco a
leggere l'immagine TLS per il filo"). A log line in the ELF loader read the
TLS segment even when there was none; the compiler took that as proof the
pointer was not NULL and dropped the checks above it, so the thread image
came from address 0. Fixed in `kernel/loader/elf.c`.

### ncurses 6.6: full-screen programs on the console and over telnet

**tested at 32 and 64 bit in QEMU** (`tools/prova_curses.sh`): a curses
program draws boxes, reverse video, colours, deletes a line, opens a window,
and reads Up, F1, Delete and Page Down as `KEY_UP`, `KEY_F(1)`, `KEY_DC`,
`KEY_NPAGE`; the screen is read back exactly from QEMU
(`tools/schermo_testo.py` matches every cell with the console's own glyphs).
**And the same program compiled inside EX-OS** with the tools CD's `gcc
-lncurses` does the same.

The real curses library, the first of the libraries MariaDB needs that are
useful to everything else as well: `libncurses.a` (`-lcurses` too),
`libpanel`, `libmenu`, `libform`, `libncurses++`, the headers, the terminfo
database, and `tic`, `infocmp`, `toe`, `tput`, `tset`, `reset`, `clear`,
`tabs`. Built from the upstream 6.6 release (signature checked) by
`tools/ncurses-exos/costruisci.sh`; in the cross toolchains' sysroots, and
on both tools CDs with its sources (group `[curses]`), so in the netinst
repositories too.

- the console is `TERM=vga`, and it has its own terminfo entry
  (`tools/ncurses-exos/exos.ti`): only what `vga.c` really does. For it the
  console learnt the sequences curses relies on: insert and delete
  characters and lines, erase characters, column and row, a scrolling
  region, reverse index, saving the cursor, reverse video. In raw mode the
  keyboard also sends F1-F12, Insert, Delete, Page Up and Page Down;
- `vga`, `linux`, `xterm`, `xterm-256color`, `vt100`, `vt220`, `ansi`,
  `screen` and `dumb` are compiled into the library: curses works on a
  system with no terminfo on its disk;
- the libc gained what ncurses asked for: `getopt`, `getopt_long`
  (`<getopt.h>`), `getpgrp`, `ttyname`, and the terminal `ioctl` numbers in
  `<sys/ioctl.h>`.

Not yet: `ncursesw`, the wide-character library, which waits for UTF-8 in
the libc (its `wchar_t` is Latin-1 today); and `SIGWINCH`, so a resized
telnet window is not noticed by a running program.

### A real terminal: termios on the console and in telnet (0.279)

**tested at 32 and 64 bit in QEMU** (`tools/prova_termios.sh`: libctest and
`tools/prove/termiosprova.c` with `tcgetattr`/`tcsetattr`/`cfmakeraw` from
libc.a, keys typed on the console in raw mode; `prova_telnet`, `prova_ctrlc`,
`prova_ssh` again).

Until now a terminal had two modes, "lines with echo" and "raw", and no
`struct termios`: `tcsetattr` did nothing. Editors, `less`, `top`, and above
all **ncurses** (the next port, which MariaDB's client and many other
programs need) cannot work like that. Now both terminals keep a Linux
`struct termios` (same values, same `ioctl`: `TCGETS`, `TCSETS`, `TCSETSW`,
`TCSETSF`, `TCFLSH`, `TIOCGWINSZ`, `TIOCSWINSZ`):

- **in a telnet session** (pty): `ICANON`, `ECHO`, `ECHOE`, `ECHOK`, `ISIG`,
  `ICRNL`/`INLCR`/`IGNCR`, `OPOST`+`ONLCR`, `VMIN`/`VTIME`. `isatty()` is
  true, and `TIOCGWINSZ` gives the client's window size;
- **on the console**, one per virtual console: with `ICANON` off the keyboard
  driver hands over keys one by one instead of lines, an arrow as its whole
  `ESC [ A`, Enter as CR, `^C` as a byte when `ISIG` is off, no echo when
  `ECHO` is off; `poll()` on stdin wakes as soon as a key is pressed.
  `TIOCGWINSZ` gives the real size (100x37 in QEMU), not 80x25.

A program that leaves the terminal raw and dies does not leave a deaf
shell: the shell (0.009) puts sane modes back before every prompt.

### A telnet session that will not come back, and the screen of the integrated NVIDIA (0.278)

**tested at 32 and 64 bit in QEMU** (`tools/prova_telnet.sh`, telnetd killed
and run again, a program of the other architecture, a session left in the
middle of `gfedit`), and the screen numbers **measured on the CQ60**.

**On the CQ60 port 23 opened and no byte came back, even after `kill` and a
new `telnetd`.** It took a reboot. Three faults in a row:

- a 32-bit program on the 64-bit kernel is `ENOEXEC`, and the shell (0.008)
  sent every `ENOEXEC` to the program associated with the file — `gfedit`.
  `gfedit` reads the machine's own keyboard, not the session, so the session
  sat in it. Now the shell says **"e' un programma a 32 bit, questo sistema
  e' a 64"** (or the other way round) and goes on;
- when the client leaves, `telnetd` interrupts the session's shell; but
  `waitpid`, woken, **went back to waiting** for the child, and the shell
  never reached the exit on the way out of the system call. Now `waitpid` and
  `thread_attendi` return `EINTR` to an interrupted process, as pipes, IPC
  and the pty already did. `telnetd` (0.011) also collects the shell, which
  stayed a zombie;
- the killed `telnetd`'s listener **stayed on port 23 in `ip.drv`**: it
  accepted every connection with nobody behind it and refused the new
  `telnetd` (`EADDRINUSE`). `ip.drv` (0.012) frees a port whose program is
  dead, both when someone asks to listen and when a SYN arrives.

**The integrated NVIDIA wrote its screen at 47 MB/s.** On the MCP77/79 the
"video memory" is RAM the BIOS set aside, and through the card's BAR1 every
pixel goes CPU -> card -> RAM: write-combining (0.275) changed nothing.
`nv50.drv` 0.008 hands the kernel the address of that RAM instead, which the
kernel maps write-combining like any framebuffer:

```
                               BAR1     stolen RAM
CPU fills the screen             47       4167   MB/s
shadow in RAM -> screen          47       1475
CPU reads the screen              4         82
```

A full 1366x768 frame of the desktop goes from about 90 ms to about 3.

### Threads reading the same file: a real `pread` and locked streams (0.277)

**tested at 32 and 64 bit** with `tools/prova_fili.sh`, which puts the threads
of one program on the same file and on the same `FILE`:

```
FILI pread 0 giri 101824      8 threads, random pread on one descriptor, 3 s
FILI posizione 0 letti 1048576 su 1048576, pezzi storti 0
FILI pwrite 0                4 threads, pwrite on different words
FILI stdio 0 righe 12000 rotte 0
FILI mutex 0                 8 threads, 20000 rounds each under pthread_mutex
```

**And the same test with the old libc** (`PROVA_CFLAGS=-L<dir with the old libc.a>`)
fails, as it must: `FILI pread 7 giri 84118` and `FILI stdio 1 righe 12019
rotte 9`. A test that passes with the fault proves nothing: the first version
lasted less than one scheduler quantum, the threads never crossed, and it
passed with both.

**Firefox showed the fault on the CQ60: pages with no text.** The log said
"Unable to load glyph" and "logins.db: file is not a database", with the font
files right on disk (same sha256). libc did `pread` as `lseek` + `read` +
`lseek`, and **threads share the descriptor table**, so the position too: two
threads reading the same file at once move the position under each other and
take home the bytes of the wrong place. Firefox maps its fonts by reading them
with `pread` from several threads.

**`pread` and `pwrite` are now kernel calls** (`SYS_PREAD` 8, `SYS_PWRITE` 9):
they read and write at the given spot without touching the descriptor's
position. A new libc on an old kernel gets `ENOSYS` and falls back to the old
way, under its own lock. And **`read`, `write` and `lseek` on a file hold the
position while they move it** (`posizione_di` in the descriptor): before, two
`read`s at once could read the same piece and move the position backwards.

**The stdio streams have a lock** (`flockfile`, `funlockfile`, `ftrylockfile`
and the `_unlocked` forms). They had none: two threads writing on `stderr`
together could write the same byte of the buffer or flush it twice. Every
function takes it by itself, once per call; whoever wants one whole line out of
several calls holds `flockfile`. It is **recursive**, and the holder is known
by its thread pointer, read from `%gs`/`%fs` with no system call.

> **What was already there, and stays:** `pthread_mutex`, conditions,
> reader/writer locks, `pthread_once` and semaphores sit on the three-state
> lock that sleeps in the kernel (`SYS_ATTESA_DORMI`/`SYS_ATTESA_SVEGLIA`);
> `malloc`, `errno` (per thread) and the mapping table had theirs. For a
> program's own atomic variables EX-OS's GCC has `<stdatomic.h>` and the
> `__atomic_*` builtins, which become `lock` instructions: no libc needed.

### Swap works (kernel 0.276) — tested in QEMU, still to be tested under pressure on real hardware

The swap partition existed since August, but did not hold under pressure:
at 32 bit the kernel stopped at the first eviction (it read a 4 MB directory
entry as a table), at 64 bit program memory got corrupted (the page was
written to disk while its owner could still write to it, the one bounce
buffer was shared by evictions and swap-ins with no lock, the owner could die
meanwhile) and a process was killed when the other CPU held the pages. Fixed
in 0.276, and pages a device uses (DMA, MMIO, framebuffer) are never evicted.
`mem` shows the area: size, what is on it, pages written out and read back
since boot. `tools/prova_swapmem.sh` (32 and 64 bit, run again with kernel
0.279) fills the RAM with `swaptest`, one alone and two at once, and every
page comes back identical. On the CQ60 the 4 GB area comes up but RAM has
always been enough. How to set it up and check it: manual,
[4, the swap area](installazione/04-dopo-installazione.md).

### USB sticks are `/USB/USB0`, `/USB/USB1`... — tested in QEMU

A stick now always goes to `/USB/USB<n>`, one number per stick inserted, the
first free one: before, it was `/USB/DRIVE0` without a partition table and
`/USB/HDD0p1` with one (most sticks formatted by Windows). A second partition
of the same stick is `/USB/USB0p2`. And two sticks on two different
controllers (OHCI and EHCI) now both appear: every controller driver asked for
the block device name `usb0`, and the second was refused; the shared mass
storage code (`drivers/usb/usb_massa.c`) now takes the first free `usb<n>`.
Tried in QEMU: a partitioned stick and a whole one at once, `/USB/USB0` and
`/USB/USB1` with their files, `eject` of one, the bar's `USB` item. Still one
stick per controller: two sticks in ports of the same controller give one disk.

### The status bar: `extaskbar` (kernel 0.255) — tested in QEMU

What background services print (WiFi, USB, the network, automount...) no
longer has to cover the command line. `extaskbar` puts a text bar on the
last line of the screen, 80 columns, with fixed-width items: `USB0
Connected` / `USB none`, `WIFI Connected`, `RX 00000000`, `TX 00000000`,
`FAIL 000000`, `LOST 000000`; also available: `ETH`, the time, `BAT`,
`TELNET`.

- `extaskbar -show` starts it, `-hide` hides the bar (the logs are still
  collected and the console stays clean), `-stop` stops it and everything
  goes back to the console as before.
- `extaskbar -menu`: which items to show, with `[x]` boxes and the count of
  the columns left - an item that does not fit is refused; changes apply at
  once. Also the memory kept for each log (64 KB unless changed).
- `extaskbar -details`: the services on the left, the chosen one's log on the
  right, live, each line with its time; `f` also keeps it in
  `/boot/<service>/log.txt`, never more than 1024 KB (the oldest lines go).
- The settings are in `$HOME/.config/extaskbar.cfg`. `extaskbar -boot:on`
  (root, or the box in `-menu`) starts it at every boot: `extaskbar -auto` is
  the first line of `/boot/avvio.sh` and does nothing unless switched on.
- How: what a process started with `&` (and its children) writes goes, while
  `extaskbar` runs, to a ring in the kernel instead of the screen; the
  commands typed in the foreground print as always, and a session opened by
  `telnetd` is not a background job. The services send their items with
  `lib/include/extaskbar.h` (the WiFi driver, `wifisim` and `automount` do).
  `-menu` and `-details` draw on the terminal's alternate screen
  (`ESC[?1049h`, new in the console), so when they close the console shows
  what it showed before; they work over telnet as well.

Tried in QEMU at 32 and 64 bit: the bar, `ping &` collected and not on the
screen, `-details`, `-menu` (an item refused when it does not fit, one
removed and another added, applied at once), `-hide`, `-stop` with the output
back on the screen, the WiFi items of the simulated card. Not yet on a real
machine; saving to `/boot/<service>/log.txt` not tried yet (the CD is
read-only).

### WiFi: the first real card, Atheros AR2425 (`ar5k.drv`) — tested

On the user's HP laptop (NVIDIA MCP77, Atheros AR2425, 168c:001c) EX-OS 64
joins the home network in WPA2 and gets its address by DHCP: telnet, ping
to the router and to the Internet, DNS and a download all go over the radio.
`drivers/ar5k` uses Linux's ath5k hardware code (ISC licence) for the chip;
association, the WPA/WPA2 key handshakes (`lib/exwifi`) and CCMP/TKIP are
done in software. Open, WPA and WPA2 networks with a password; WEP,
Enterprise and WPA3 are refused with the reason. The radio is switched on
through the laptop's embedded controller. `tools/prova-ar5k/prova.sh`
checks the connection code on the host against a pretend access point (23
of 23). Still slow (about 50 KB/s: the driver looks at the card every 10 ms
instead of using its interrupt), and the driver has to be started by hand.

### Libraries: a real dynamic loader, OpenSSL at 64 bit, iconv

- **`dlopen` loads ordinary ELF shared objects** (`lib/libc_dl.c`, static
  libc), at 32 and at 64 bit: the libraries a program needs (DT_NEEDED,
  searched in `LD_LIBRARY_PATH`, DT_RUNPATH with `$ORIGIN`, `/lib`,
  `/exos/lib`...), every relocation a PIC library has, constructors and
  destructors, `__thread` variables (one block per thread), `dlclose` that
  unmaps, `dladdr`. EX-OS programs are static and keep no symbol table, so the
  libc carries its own: `lib/libc_esportati.h`, written by
  `tools/libc-esportati.py`, gives a library every libc function of the
  program that opened it; it stays out of programs that never call `dlopen`.
  The cross compilers now accept `gcc -fPIC -shared`
  (`tools/gcc-exos/specs-condivise.sh`). `tools/prova-dl/prova-dl.sh`: 14 of
  14 inside EX-OS, 64 and 32 bit. Not handled: the initial-exec TLS model in
  a library (refused with a message), lazy binding (everything is bound at
  load). It is the first piece a native `rustc` needs (procedural macros are
  shared objects).
- **QuickJS at 64 bit**, thanks to it: as at 32 bit the two JavaScript
  engines are libraries, `/exwin/lib/exjs.so` and `/exwin/lib/quickjs.so`,
  now ordinary ELF objects that the ExJs stub opens with `dlopen`
  (`tools/costruisci-utente64.sh`, step 6). `tools/prova-dl/prova-js.sh`
  runs the same script on both inside EX-OS 64 and gets the same answer. Not
  yet tried in the browser at 64 bit.
- **OpenSSL at 64 bit**: `tools/openssl-exos/costruisci.sh 64` (since 0.279
  OpenSSL 4.1.0 with sockets and threads, see above).
  Inside EX-OS 64, `provatls www.example.com` makes a TLS 1.3 handshake over
  the EX-OS network, verifies the certificate and reads the page. libcrypto,
  libssl, the headers and the CA store are on `dist/exos64-tools.iso` and in
  `netinst_64`.
- **`iconv`** in the static libc: UTF-8/16/32, ASCII, Latin-1, Latin-9,
  Windows-1252, CP437, with `//TRANSLIT` and `//IGNORE`.

### WiFi: the `wifi` command and the icon next to the clock (kernel 0.250)

The connection manager and its two faces, at 32 and at 64 bit:

- **`wifid`** (`bin/wifid`) is the one process that decides which network the
  radio joins. It keeps the saved networks, connects at start-up and again
  after a drop (the strongest saved network, or the one marked default),
  gives the address to `ip.drv` (DHCP or static, per network) and, when the
  radio drops, moves the way out back to the Ethernet card. Passwords are
  never stored: it keeps the key derived from them (PBKDF2), encrypted with
  AES-256-GCM, one key file per user (`/cfg/wifi/root.*` for root,
  `~/.exwin/config/wifi.*` for a user).
- **`wifi`** (`bin/wifi`): without arguments it shows the state, the signal
  and the speed; `wifi -config` opens a menu (networks heard, hidden
  network with every field, saved networks, disconnect, connect at boot);
  `-showlist`, `-connect:SSID [-save] [-default]`, `-disconnect`,
  `-forget:SSID`, `-default:SSID`, `-boot:on|off` do the same from a script.
- **The desktop**: an icon next to the volume, grey with an X when not
  connected, green with the signal bars when connected; a click opens the
  panel (`exwin/bin/exwifi`) with the list, the form (SSID, hidden, security,
  password, save, default, DHCP or static IP) and Disconnect / Default /
  Forget. Every change shows a notice next to the icon that goes away by
  itself.
- **Who may change what**: root may connect at boot, before anyone logs in
  (`wifi -boot:on`); every user then uses that connection, and only root
  changes it. When root has not switched it on, each user runs and manages
  their own. To know who is asking, kernel 0.250 adds `proc_uid()`, the uid
  of another process (an IPC message does not carry it).
- `ip.drv` 0.011 moves to another card while running (`IP_MSG_LINK`), and
  `dhcp` 0.003 gives its port back when it exits (a second `dhcp` used to fail).
  The shell keeps 16 background jobs instead of 8: a boot script with the
  network, USB, telnetd and `wifid` starts nine.

**The first real card is the Atheros AR2425 (see above).** Everything above was tried in QEMU, at
32 and 64 bit, with `wifisim.drv`, a simulated card with five networks (WPA2,
open, WEP, hidden) that carries the frames over the Ethernet card: list,
wrong password refused, WPA2 with DHCP and with a static address, hidden
network, a drop and the reconnection, default and forget, connection at boot
before login, a user refused when changing root's network, the icon and the
panel. The security every driver will share is in `lib/exwifi`: the WPA/WPA2
keys, the 4-way and group key handshakes (client side), CCMP, TKIP with
Michael, and WEP; `tools/prova_exwifi.sh` checks it on the host against the
IEEE 802.11 and RFC test vectors (41 of 41); `ar5k.drv` uses it. To do: other
chips, WPA3 and WPA2 Enterprise.

### ExWin: every control can be hidden and switched off

**tested in QEMU** (`tools/prova_exwin_stato.sh`: the project is compiled
inside EX-OS and tried with the keyboard) — asked in correzioni.txt.
`ex_set_visible(c, 0)` hides a control without destroying it;
`ex_set_enabled(c, 0)` leaves it in place, dimmed, showing whatever the program
puts in it, but the user cannot press it or type in it. They work on every
kind of control; `ex_is_visible` and `ex_is_enabled` say how it stands. Before,
a disabled control could be told apart only if it was a button, a checkbox or
a radio. In exide they are two properties, `visibile` and `attivo`, and on the
form they can be told at a glance. The EX-IDE manual explains them in Italian
and in English.

**Mouse over** (`tools/prova_exwin_sulmouse.sh`): with the `sulmouse` property
a control gets one more handler, `<Name>_MouseOver()`, called when the pointer
arrives over it; `ex_show_popup_pointer("text", "0", "0", "0")` shows a box by
the pointer, with background, text and border colours written as
`"255,255,255"` or `"0"` for the defaults. Trying it showed that in programs
made with exide the `_Changed` and `_Enter` handlers of text boxes were never
called: now they are (exwin.so 0.015, exide 0.024; open the project and save
it once).

### Installing without a CD drive: `make installa`, and the guide (kernel 0.240)

**tried in QEMU; on hardware it is under way** — for a PC with neither floppy
nor CD. `make installa` builds `dist/installa.img`: 1.44 MB loaded whole into
RAM (so it boots from a stick), with the disk tools, the network and
`netupdate`. The small running system is installed on the disk, and from
there the rest comes from the network. The step-by-step guide is in Italian
and in English, page and text: `exwin/doc/installa-usb.html`,
`exwin/doc/installa-usb.en.html`, `INSTALLA-USB.txt`, `INSTALLA-USB.en.txt`
(generated by `tools/doc-installa-usb.py` from one source).

From the first trial on the real PC: the SATA disk in native mode is found,
but in DMA it stayed stuck («timeout BSY»). From 0.240 those channels work in
PIO and a disk left busy is reset.

**0.246**: the extra processors run programs (SMP stage 3). One lock on the
kernel, taken on entry (interrupts, exceptions, system calls) and released on
the way back to ring 3: one processor at a time in the kernel, programs on
all of them. A GDT and a TSS per processor, the current process per
processor; the lock is a ticket lock (first come, first served). Two
different programs use two processors; the threads of one program do not,
until there is TLB shootdown between processors (stage 4). **Off by
default**: `smpprova -accendi` turns it on until the next reboot, `smp = 2`
in `kernel.cfg` at every boot. `smpprova` measures the work done: in QEMU
with KVM, 4284 rounds for one program on one processor, 4296 alone on two
(no loss), 8152 for two together on two processors, 12638 for four together
on four. With one processor nothing is switched on. **On the real PC**
(Core 2 Quad, NVIDIA MCP73, 10 October): after `smpprova -accendi` two
programs together do 2.04 times the work of one, four do 3.32; network, DNS
and `netupdate` work with the processors running. A short telnet session:
long use and ExWin are still to be tried.

**0.247**: writing to ext2 takes far fewer disk commands. For every
kilobyte appended to a file the driver issued nine (bitmap, descriptor,
zeroed block, pointers, data): blocks are now taken in groups of up to 64
with one bitmap write, a new data block is not zeroed on disk if it is about
to be written, and the pointer block is written once per call. When
`write()` returns the disk is as consistent as before. `netupdate` 0.028
writes in 64 KB pieces instead of at every packet. Tried in QEMU: Exilla
(290 MB) installs in 5 minutes instead of 9, the disk passes Linux's
`e2fsck` and the files have the right hashes. On a disk in PIO the gain
should be larger: to be measured on the PC. Deleting is still slow (one
block at a time).

**0.248**: deleting a file on ext2 no longer costs five disk commands per
kilobyte. The group's bitmap stays in memory while a file's blocks are freed
and is written once, with the descriptor. In QEMU `rm` of 50 MB goes from
more than twenty seconds to about six, and the disk passes `e2fsck`.

**0.249**: ext3 and ext4 volumes are **read**: extent trees, 64-bit group
descriptors, `flex_bg`, large inodes, indexed directories (read linearly).
Such a volume is mounted **read-only** and the log says why; plain ext2 is
written as before. Writing ext3/ext4 is planned as a module loaded after
boot. Not handled: `meta_bg`, encryption, compression, and files whose data
sits inside the inode (`inline_data`), which are refused with a message.
Tested in QEMU at 32 and at 64 bit on volumes made by Linux's `mke2fs`
(ext4 with 1 KB and 4 KB blocks, ext3, ext2): a 5 MB file, a sparse file
and a small one have the same SHA-256 as on the host, a directory of 400
files lists whole, and writing is refused. New command `sha256sum`.

**0.250**: `proc_uid()`, the uid of another process, for the WiFi manager
(see "WiFi" above). The 32-bit kernel changed only in the system-call table.

**0.251**: a disk whose status shows BSY together with an error left over from
the previous command (the user's NVIDIA MCP77 laptop, after it refuses READ
NATIVE MAX) no longer loses its partitions at boot: the error bits are read
only once BSY is clear, as the ATA standard says, and a partition table that
cannot be read is retried and logged. Before, the system installed fine and
then found no root. Also for the USB keys (`make usb`, `make usb64`): when the
BIOS boots the key as a hard disk, the loaders read it by LBA and copy it into
RAM anyway - tried on the laptop, whose BIOS does exactly that.

**0.252**: `shutdown` turns a real PC off. Until now only emulators were
switched off (their fixed ports) and a real machine stopped on "it is now safe
to switch off". `kernel/arch/x86/acpi.c` reads the ACPI tables at boot (RSDP,
RSDT/XSDT, FADT, and the `_S5_` values from the DSDT) and writes what it found
in the log - `dmesg` tells what shutdown will do on that machine - and
shutdown writes the S5 state to the power-management ports, switching the
chipset to ACPI mode first if needed. `reboot` tries, in order, the ACPI reset
register, the keyboard controller, the chipset's 0xCF9 port and a triple
fault. Tried in QEMU (the shutdown goes through ACPI); on the user's laptop
not yet.

**date 0.002**: **the time from the network**. `date -ntp` (also `-npt`) asks
`pool.ntp.org`, or `-ntp:SERVER[:PORT]`, and sets the clock on the tick of
the next second, with half the network delay added (SNTP). NTP gives UTC and
the machine's clock keeps local time: the zone in `/boot/fuso.cfg` converts
it (`date -fuso:+1,ue`: hours from UTC, minutes allowed, `ue` for European
summer time, decided on the UTC instant); without the file Italy is assumed
and the command says so. An answer that is not ours, a Kiss-o'-Death or a
silent server leave the clock alone; without root it shows how far ahead or
behind the clock is. It talks to the stack over IPC like `host` (BSD sockets
are not in the shared libc), so it stays on the floppy (28 KB free).
`tools/prova_ntp.sh`: summer, winter, both changes of the hour, Kiss-o'-Death,
a silent server and the real `pool.ntp.org`, at 32 and 64 bit.

**netupdate 0.032**: **the sources from the repository**. Next to
`.../netinst` and `.../netinst_64` there is `.../netinst_src`
(`make netinst-src`): one archive for 32 and 64 bit with the files git
tracks - what goes to GitHub. `netupdate -install:sourcecode` downloads it
(in 16 MB pieces when needed, resuming), checks its hash and opens it in
`/src/exos-<version>`; a new version goes into a new directory, and the
sources stay out of the register (`-check` leaves them alone). `tar` (0.004)
and Archivi restore the execute bit written in the archive: scripts came out
0644. `tools/prova_sorgenti.sh` (QEMU, a disk installed from the CD).

**0.265, ext4.mod 0.004**: **ext4 is written** - the volumes today's
`mke2fs -t ext4` makes, with metadata_csum, 64bit, flex_bg, orphan_file and
groups left uninitialised. The extent tree is written
(`kernel/moduli/ext4/estesi.c`: an extent grows, a new one goes in, a full
node splits, a full root moves into a block of its own; truncation cuts the
tree), and every piece of metadata carries its checksum as Linux computes it
(`somme.c`: crc32c of the superblock, descriptors, bitmaps, inodes, extent
blocks, the 12-byte tail of every directory block, attribute blocks; crc16
descriptors for uninit_bg). A group never initialised gets its bitmap built
at the first allocation, as Linux does; a new inode is written whole, with
its extra space and creation time; an indexed directory on metadata_csum
gets a checksum tail in every block before its index is dropped. The journal
writes and replays Linux's checksums too (CSUM_V3). The two known limits of
ext3 are gone: a long `write()` is cut into pieces of 256 KB, each inside a
transaction of its own, and the superblock goes through the journal.
`tools/prova_ext4.sh` (QEMU, with `tools/prove/estesi.c`): four ext4 made by
Linux - 4 KB blocks with a hashed directory, 1 KB blocks without flex_bg
where EX-OS fills uninitialised groups and grows an extent tree two levels
deep, a checksummed journal left by debugfs with a revoke, uninit_bg without
64bit - written, cut and grown back, every file identical byte for byte,
`e2fsck` clean, EX-OS's checksummed transaction replayed by `e2fsck`, a
crash repaired. Still read-only: inline data, bigalloc, quota, encryption,
casefold, a volume with orphans pending.

**0.265**: **ext3 is written**, with its journal (`/dev/ext4.mod` 0.003,
`kernel/moduli/ext4/giornale.c`). Every change to the metadata - bitmaps,
descriptors, inodes, pointer blocks, directories - goes to the journal first
as a whole transaction and only then to its place; file data reaches the
disk before the commit ("ordered" mode, ext3's default). The journal format
is Linux's (jbd2): a volume EX-OS was writing when the power went is put
right by Linux, its `e2fsck` or EX-OS itself. At mount EX-OS replays a
journal left by Linux (scan, revoke, replay, as jbd2). `mount -r` writes
nothing, not even to replay the journal. A transaction is committed at the
end of every operation, at a file's close, at `sync`, at unmount and after 5
seconds. The kernel has three new hooks in the ext2 interface (ABI 4).
Found while testing: the 64-bit CD had no `umount`. `tools/prova_ext3.sh`
(QEMU, 32 and 64 bit, 27 of 27): a journal written by debugfs with a revoke
replayed as Linux does, `mount -r` leaving the partition identical byte for
byte, ext3 with 4 KB and 1 KB blocks written (identical files, `e2fsck`
clean, needs_recovery off), EX-OS's last transaction replayed by `e2fsck`,
and a QEMU stopped without `umount` that `e2fsck` repairs without losing
what had been written. Next: ext4 writing (extents, metadata checksums) - done, see above.

**0.264**: a faster disk, without losing safety. **A disk lock**: the
controller, its DMA buffer and the sector cache had none, and swap and the
raw-sector calls run outside the VFS lock, so two commands could interleave
on one channel or the cache take back old data; now one at a time, CD
included, and a failed write drops the sectors it touched from the cache.
**Read-ahead** of 128 KB, only when a read goes on from where the last one
ended and never past the partition; every write throws it away. Word copies
instead of byte copies. In the module (ext4.mod 0.002) a file being
appended to keeps 128 KB of blocks reserved between write()s and the
superblock counters are written at close; the blocks left over are freed at
close, sync, unmount and before any other operation. In QEMU, ext2 with
4 KB blocks, 32 bit: writing in 4 KB pieces from 5.5 to 14.4 MB/s, in 64 KB
pieces from 19.7 to 30.9; reading in 4 KB pieces from 20.6 to 63.0, in 1 MB
pieces from 72.8 to 172.5 (up to 218 at 64 bit).
`tools/prova_disco_veloce.sh` checks every byte read back, also after an
in-place rewrite, and runs `e2fsck` at the end.

**0.263**: **kernel modules**, and the first one is ext2 writing. Reading
ext2/ext3/ext4 stays in the kernel; the code that writes left the kernel and
is `/dev/ext4.mod`, which the kernel loads at boot right after mounting the
root (`kernel/loader/modulo.c`, the same loader at 32 and 64 bit: an ELF
shared object with RELATIVE relocations only). The build appends to the
module the kernel version it is made for, the architecture and its SHA-256;
if they do not match the module is **not** loaded, the screen and the log
say what was expected, and ext2 volumes stay **read-only** (ext3/ext4 are
anyway, for now). `modulo` lists the loaded modules; `modulo carica -forza
FILE` loads one anyway, after the warning and a typed `SI` - never
automatically. An ext2 root starts read-only and becomes writable when the
module registers. `install` copies the module with the kernel, and the
floppy, the CDs and netinst carry it. ext2 takes four mounts instead of two.
`tools/prova_modulo.sh` (QEMU, 32 and 64 bit): EX-OS formats and writes an
ext2 (mkdir, cp, mv, rm, rmdir, indexed directories; identical files,
`e2fsck` clean), a damaged module or one made for another version is
refused, an ext4 made by Linux is read and not written.
`tools/prova_modulo_disco.sh`: a disk installed from the floppy boots, its
root becomes writable and is written. **netupdate 0.031: system
components.** An `elenco.txt` line can end with the column `essenziale`;
`tools/mknetinst.sh` writes it for the files matching
`tools/netinst/essenziali.txt` (kernel, second stage, every `dev/*.mod`,
libc, sh, login, mount, install, netupdate). A machine missing one gets it
with the changed files, `-check -yes` included, instead of it being an
optional file "never installed". Older netupdates ignore the column: **when
updating to 0.263 answer "si" to "Installo anche quelli?" or use
`-yesall`**, otherwise the new kernel arrives without its module and the
disk boots read-only (the kernel says so on screen, with the remedy). Next:
the ext3 journal, then ext4 writing (extents, metadata checksums) in the
module.

**0.260**: `rename()` moves files and directories between directories on
ext2 (until now it renamed in place only and answered ENOSYS otherwise). A
directory that moves gets its `..` rewritten and its link moves from the old
parent to the new one; moving a directory into itself is refused. Found by
**libgit2 on 64-bit EX-OS**: it writes every object to a temporary file and
moves it into `.git/objects/xx/`. libgit2 1.9.6 (with HTTPS through OpenSSL)
now builds for EX-OS (`tools/libgit2-exos/costruisci.sh`) and, in QEMU, a
test program does init, commit, status, log, branch, diff and a local clone
(16 of 16); the repository it writes passes the real `git fsck`. Also new:
the shared FTP/FTPS library and `/bin/ftp` as a full ftp shell with FTPS
(see the network manual), and a "loading, please wait" box with an hourglass
for every big program. FAT still renames in place only.

**0.259**: stat no longer reports every file on ext2 and FAT as read-only, a
leftover from when those filesystems were not written: programs saw files
without write bits. The volume, the inode's permissions or the FAT attribute
now decide. Found by the news of the day: **the Rust compiler runs on 64-bit
EX-OS**. `rustc` is cross-built for the host `x86_64-unknown-exos` (one
static program of 131 MB, LLVM 23 inside) and, in QEMU, `rustc -O ciao.rs`
compiles a program and links it with the native gcc, and the program runs
(collections, threads, a caught panic, a child process). Not yet: cargo, the
tools CD, a real machine.

**0.258**: `/dev/null` exists. On EX-OS `/dev` is the drivers' directory on
the disk, so a program opening `/dev/null` got an error - read-only, from a
CD. It is now a device of the kernel: reading gives end of file, writing
takes everything and keeps nothing, at 32 and at 64 bit; `cmd > /dev/null`
works in a redirection too. Ported software opens it all the time: Rust's
`std::process` does for every stream it is told to ignore. That is the other
news, for the native Rust coming at 64 bit: `std::process::Command` works on
EX-OS (a backend on `spawn_ex`: PATH lookup, pipes, environment, working
directory, exit codes - 7 of 7 in QEMU), and so does `panic=unwind`
(`catch_unwind`, `Drop` while unwinding, threads - 8 of 8). Also `abort()`
now ends a program at once (`_exit`): it ran the exit handlers, and one
waiting on a lock the aborting code held hung the program for ever.

**0.257** (64 bit only): the RAM above 4 GB is used. Until now the 64-bit
kernel used only the RAM below 4 GB - on an 8 GB machine half stayed idle, and
even a 4 GB machine has a part above 4 GB, moved there by the BIOS to make room
for the devices. It is now a second pool of the physical memory manager,
given to programs' own pages (heap, stack, mmap) as they touch them; page
tables, kernel stacks and DMA buffers keep the RAM below 4 GB, which 32-bit
devices can reach. `mem` counts it. Tested in QEMU with 6 GB: one process takes
3.5 GB, writes and reads back every page with no error, three times in a row,
and the memory in use afterwards is what it was before; with 2 GB nothing
changes. The 32-bit kernel is identical.

**0.256** (64 bit only): a process gets almost 4 GB of address space instead
of 3. The framebuffer, the one thing of the kernel that sat between 3 and 4 GB
of every process, is seen by the kernel from above 4 GB, through an alias all
address spaces share; the user space ends just below 4 GB, and the heap's
ceiling goes from about 2681 to 3705 MB. Memory is still taken only when it
is touched. Tested in QEMU: Exilla in its window, the libc self-test, C++
threads. The 32-bit kernel is identical, instruction by instruction. Next:
processes above 4 GB and RAM above 4 GB.

**64-bit tools, 16 October 2026**: **FreeBASIC** 1.10.1 runs on 64-bit
EX-OS. FreeBASIC has no assembly backend of its own at 64 bit, so it goes
through C (`-gen gcc`): `tools/freebasic-exos/prepara-fb64.sh` builds the
runtime (libfb) with `x86_64-exos-gcc` and the native `fbc`, and `make
tools64` puts them on `dist/exos64-tools.iso` (fb group). In QEMU the native
`fbc` compiles a program inside EX-OS 64-bit with the native gcc, as and ld,
and the program runs (`tools/freebasic-exos/prova-fb64-nativo.sh`).
**Exilla (Firefox) runs at 64 bit**: built for `x86_64-unknown-exos`
(`EXOS_ARCH=x86_64 tools/exilla/gecko-costruisci.sh`), it opens its window in
ExWin inside EX-OS 64-bit, draws the test page and opens a second one typed
in the address bar (`EXOS_ARCH=x86_64 tools/exilla/prova-finestra.sh`, QEMU
with 2 GB); `make netinst64` now carries the `exilla` package (306 MB). On the
way: libstdc++ with threads for the 64-bit toolchain, the 64-bit format
macros of `<inttypes.h>`, the six `<fenv.h>` functions openlibm's amd64 build
does not export, and SpiderMonkey's JIT reservation cut to 140 MB - a 64-bit
process on EX-OS still has the 32-bit address space (about 2.6 GB), to be
widened. gcc and g++ were also tried on the real laptop. Not yet tried on a
real machine: Exilla and FreeBASIC.

**0.255**: the status bar (`extaskbar`, above): the last line of the screen
can belong to it, the consoles have the alternate screen (`ESC[?1049h/l`),
and what background processes write goes to a ring that `extaskbar`
collects (`SYS_EXTASKBAR`), only while it runs. The shell marks `&` jobs
(`SPAWN_F_SOTTOFONDO`) and now always clears the spawn flags it used to leave
as they were on the stack.

**0.254**: on the laptop `reboot` then stopped for good inside the keyboard
controller step. The chipset's reset port 0xCF9 is now tried before it (a
write to a port nobody decodes does nothing), and each of the ten 8042
attempts prints its line. Not yet tried on the laptop.

**0.253**: `reboot` on the laptop stopped right after "Sincronizzazione
filesystem... ok". Its firmware declares no ACPI reset register, and the waits
between the other methods were counted loops that lasted under a millisecond
on its CPU. Each method now waits about half a second, measured on the I/O
port 0x80 as Linux does; the keyboard controller gets its reset command ten
times; and each method prints its own line on the screen
("Riavvio: controller della tastiera (8042)", "Riavvio: porta 0xCF9",
"Riavvio: triple fault"), so the last line shown says which one the machine
did not take. Not yet tried on the laptop.

**0.245**: SATA disks behind an AHCI controller (`kernel/block/ahci.c`).
Controllers that declare themselves AHCI are always used, and their disks take
a place among `hd0`..`hd3` like the others: in QEMU the system installs to,
reads, writes and boots from an AHCI disk. For controllers that offer the same
disk twice (IDE registers and AHCI, like the NVIDIA MCP73 of the test PC,
where only PIO works through the IDE registers) the system starts as always
and moves to AHCI afterwards: with `ahci = 1` in `/boot/kernel.cfg` at every
boot, or with the command `ahci` for the current session only, which is the
way to try it without risk. `ahci -t` is the same pass with a reset of the
controller, as Linux does on the MCP77: it reads samples through IDE, passes,
reads them again through AHCI and, if anything differs, reboots after 60
seconds without writing to the disk; it also takes the DVD reader away until
the next boot. After it `ahci -s` writes `ahci = 2`, the same pass at every
boot. On the MCP77 laptop reads went from 5.3 to 76 MB/s, but under load the disk
once stopped answering (see `in_lavorazione.txt`, voce 58): not proven safe yet.

Since kernel 0.299 `guardia SECONDS` resets the machine unless it is called
again in time, and `guardia 0` turns it off: it is for remote tests on a real
PC that a fault would leave stuck. The countdown lives in the kernel, so it
fires with the disk stopped or the network down too; the reset does no sync.
From the PC `tools/guardia-pc.py` keeps it alive, one call every 30 seconds
against a margin of 120. At half and three quarters of the time the kernel logs
who holds the locks. `dmesg -segui` shows warnings and errors as they come, and
`tools/prova_carico_pc.py` runs a remote disk load test in a single session,
because telnetd serves one at a time. Since 0.300 AHCI timeouts last as long as
stated: they used to run out after about 2 seconds, and fired falsely when the
thread stopped. netupdate 0.039 rewrites a fragmented kernel and no longer says
to reboot when the boot map was not updated.

**Since kernel 0.319 every processor works by default** (voce 92). `smp = 2`
is the default in `/boot/kernel.cfg`; it is a mode, not a number: 2 means
every processor the ACPI MADT or the MP table lists runs programs (1 parks the
extra ones, 0 only counts them, for a board that does not boot with them).
There is no ceiling of 16 any more: the list of processors and every
per-processor table (GDT, TSS, current and idle process, kernel lock, CR0.WP,
frequency) are as long as what the machine has; the limit left is the xAPIC's
8-bit numbering (x2APIC is not driven yet). `sysconf(_SC_NPROCESSORS_ONLN)`
gives the true number (it said 1), so Firefox, FFmpeg and Mesa size their
threads on it; `/proc/stat` has the real time of each processor (it split the
total evenly) and `/proc/PID/status` a `Cpus_allowed_list` line.
**Affinity and reserved processors**: `sched_setaffinity`,
`pthread_setaffinity_np` and `sched_getcpu` are real (`SYS_CPU_AFFINITA`
265), and the new `cpu` command lists the processors, sends a process's
threads to given ones (`cpu -p PID 1,3-5`), starts a command already there
(`cpu -x 2-3 CMD`), and reserves a processor to one process (`cpu -r PID 2`,
`cpu -R 2 CMD`): its threads go there and nobody else runs on it, until it
ends or `cpu -l 2`. Processor 0 cannot be reserved. **A scheduler fault fixed
on the way**: a process working alone handed the processor to the idle task for
one tick at the end of every quantum (1 in 5, 20% of any program that
computes); found because two programs on one processor did 1.25 times the
work of one alone. Tested in QEMU at 32 and 64 bit: `tools/prova_tutti_core.sh`
(1, 2, 4 processors under KVM: 2.00 and 3.8 times the work of one; 20
processors found and at work, emulated) 22/22, `tools/prova_affinita.sh` 9/9
(two programs pinned to one processor 1.00, to two 2.00, three beside a
reserved one 2.93). **Kernel 0.320**: shutdown, reboot and halt move to processor 0
first; asked from a program on processor 1 the 0.319 stopped at
"Spegnimento fra 3..." (the countdown waited for the clock, which rises on
processor 0, while holding the kernel's lock); the clock waits of the CD
drives and the floppy let the lock go by. **Kernel 0.321: the threads of one
program run on several processors at once** (voce 92 b, SMP stage 4; up to
0.320 they took turns on one processor, so Firefox, with its 60-70 threads,
used one core at a time). When the kernel takes a page away from a program
(munmap, the swap), makes it read-only (mprotect, fork's copy-on-write) or
moves it (copy-on-write), every other processor running that program is told
to drop its TLB, and the kernel waits for all of them (TLB shootdown: a
message on vector 0xF2 that does not take the kernel's lock). munmap, sbrk and
a thread's stack send one message per call, not one per page. A fault on a
page another thread has just brought in goes back at once instead of killing
the thread; `exec` from a thread ends its brothers and frees the old memory
when the last one has left it. The C programs built with the cross gcc need
the sysroots' libc of 8 November or later to see the true number of
processors (`sysconf` said 1 in the older one): programs linked statically
before, Firefox among them, must be linked again. `smpprova -fili N`
measures N threads of one program. Tested in QEMU:
`tools/prova-fili-core/prova-fili-core.sh` 8/8 at 32 and 64 bit (2 threads
1.97 times the work of one, 4 on 4 processors 3.16; the other thread stops on
its fault as soon as munmap or mprotect returns; a child forked while a
thread writes sees the page as it was) - and with a kernel built without the
shootdown the same test says NO three times.

Since kernel 0.297 the 64-bit system wakes the extra processors too, as the
32-bit one does: `smpprova -accendi` puts them to work until the next reboot,
`smp = 2` in `/boot/kernel.cfg` at every boot. Programs run on all of them;
inside the kernel there is one processor at a time; since 0.321 the threads
of one program run together too. `ahci -m FILE` measures how many KB/s a file is
read at. Confirmed on the real PC on 9 October, at the third attempt: the
disk moves to AHCI and the 35 MB of `cc1` are read at 59 MB/s, against about
3.4 MB/s in PIO. On that controller the port had never been used in AHCI:
switching AHCI mode on drops the link, which has to be brought back before
the disk's signature can be read. `install` (0.006) recognises such a machine
by itself: it moves the disk to AHCI before copying and, only if that works,
writes `ahci = 1` in the installed `kernel.cfg`; on an installed system
`ahci -s` does it.

**0.244**: on leaving the graphics the text console was full of lines that
looked like faults and were not. The log of graphical programs (`SYS_LOG`:
every style sheet the browser loads, every error of a page's script) was also
written on the console; it now goes to the serial line and to the log `dmesg`
reads, and nowhere else. The browser uses that log instead of `printf`. And
"ENTROPIA: jitter...", which appears at the first encrypted connection on a
machine without RDRAND, is no longer written as `[ERROR]`: it is the news that
the random bits were gathered.

**0.243**: the graphics console was slow on the real PC. Measured there with
`fbprova` (1024x768 at 32 bit, NVIDIA integrated video): reading from video
memory runs at 28 MB/s against 10,000 for RAM, and scrolling copied the screen
onto itself, that is, read all of it back at every line: a tenth of a second
per line. Scrolling now never reads from the screen: the cells are in RAM, and
only those that show a different character after the scroll are redrawn. Also
`mtrr.c`, written in September and never connected for lack of a machine to
try it on, is now called: it declares video memory write-combining, and gives
up saying so (`dmesg MTRR`) if anything is off. In QEMU the console scrolls
correctly. Measured on the PC after the update: `MTRR: framebuffer 0xd0000000,
4096 KB combinabili in scrittura`, and writing to the screen goes from 160-345
to 1335 MB/s.

**0.242**: the kernel keeps a log of its own messages, and the new command
`dmesg` reads it: the boot (the first 32 KB, never overwritten) and the latest
messages, including those the log level hides on screen. `dmesg WORD` shows
only the lines containing it. It comes from the trials on the real PC driven
over telnet: without a serial cable there was no way to know what the kernel
had said at power-on. From the same trials: the shell exits when its input
ends (every dropped telnet session left a live shell holding its
pseudo-terminal, and at the fifth nobody could log in); `nforce.drv` 0.006
transmits (a transmit ring of 8 descriptors was too small for the card: it
received and sent nothing; with 64 it works, tried on the PC with
`nforce.drv -p`); `audio -i` recognises the MCP73 audio (ALC888 codec);
`netupdate -check -yes` and `-yesall` update without asking.

**0.241**: the system installed, but on rebooting from the disk the kernel
could not find its root. It looked on `hd0` only, and a SATA disk on a native
channel sits in the first free place, which may be another. It now looks at
every disk: first each one's active partition, then the first ext2 it finds.
To update a disk already installed: boot from the new stick,
`mount hdNp1 /disk`, `install -a /disk`.

### A real motherboard: SATA disk and NVIDIA network (kernel 0.239)

**to be tested on hardware: QEMU emulates neither** — from the report of a PC
with an NVIDIA MCP73 chipset and a Core 2 Quad (`sonda/mb_oem_000`):
- **The SATA disk.** The controller shows up as IDE in *native mode*: its
  registers are not at 0x1F0 and 0x170 but where its BARs say. The kernel
  looked only at the two usual places and did not see the disk. It now looks
  on the PCI bus for IDE, RAID and SATA controllers that are not in AHCI and
  adds their channels; the disks found take the free places among `hd0` to
  `hd3`, so `disk`, `fdisk` and the installer do not change. The usual disks
  stay where they were (this one tried in QEMU).
- **The network.** `/dev/nforce.drv`, for the Ethernet built into NVIDIA
  nForce chipsets (MCP67, 73, 77, 79): registers in memory, no interrupt, the
  PHY read as it is. `netdetect` recognises it and starts it. `-d` prints the
  registers, the PHY and the counters of the running driver, `-v` tells the
  power-up step by step. Confirmed on the real board (MCP73) with 0.008 on 8 October:
  at boot `dhcp` gets the address and the gateway answers ping in 20 ms, at
  1000 Mbit. There were three faults: the transmit ring of 8 descriptors, too
  small for the card (it did not transmit); the address filter, which let only
  broadcasts through (the DHCP offer was dropped); and short waits done with
  `usleep`, which stretched the power-up beyond ten seconds. `-p` tries it
  alone.
- **HD Audio on nVidia bridges** (`hdaudio.drv` 0.003). On the test PC the
  codec answered, the self-test passed and nothing was heard. Two things:
  nVidia controllers read the stream memory without looking at the CPU
  caches until three bits are set in their PCI configuration (0x4C, 0x4D,
  0x4E), and the driver now sets them; and the volume set only the left
  channel, leaving the right as it is born (muted, on an ALC888).
  `hdaudio.drv -d 1` prints the whole codec - connections, amplifiers, pins,
  streams - without writing anything, even while the driver runs; `-c 0`
  leaves the nVidia bits alone, `-k N` picks the codec. On the real PC it is
  now heard (10 October). Random gaps and distorted pieces remained: at the
  end-of-half interrupt the position counter can still read just before the
  boundary, and the wrong half was refilled. 0.004 moves the boundary by a
  quarter of a half and writes the counts of each playback to the kernel log
  (`dmesg hdaudio`). To be listened to again.
- **Groundwork for 64 bit.** EX-OS will have a 64-bit version beside the
  32-bit one, from the same source: `make ARCH=x86_64` (default `i386`, and
  unless said nothing changes). Two repositories, `netinst` and `netinst_64`:
  `netupdate` 0.029 knows which machine it was built for, `versione.txt` says
  `arch`, and a repository for the other architecture is refused. The staged
  plan is in `in_lavorazione.txt` (`@EXOS-64`). The first stage is done: the
  kernel reaches 64-bit mode in QEMU (`tools/prova_kernel64.sh`), with the
  same loader; on a Pentium it says there are no 64 bits. It is not a system
  yet. Second stage half done: all the shared kernel COMPILES at 64 bit (the
  six processor files remain to be rewritten), and at every step the 32-bit
  kernel came out identical, instruction by instruction.
  Third stage done: the SHARED kernel runs at 64 bit. `make ARCH=x86_64
  kernel64` compiles the same sources as the 32-bit kernel, minus the three
  processor files and plus those in `kernel/arch/x86_64` (entry, segments,
  interrupts, context switch, four-level tables), and in QEMU it goes
  through the whole start-up - memory, scheduler, system calls, the CD -
  and starts in ring 3 an ELF64 program that makes system calls, sleeps and
  comes back. The 32-bit kernel stayed identical at every step. It is not a
  system yet: the libc and the programs are missing (stage 4), and at 64 bit
  there are no signals, shared libraries or drivers.
  The 64-bit version has no floppies: `make iso64` makes the CD
  (`dist/exos64.iso`), `make netinst64` the repository (`dist/netinst_64`),
  `sudo make usb64 DISPOSITIVO=/dev/sdX` the USB key, `make tools64` will
  make the tools CD once they exist.
- **The 64-bit USB key boots with its root in RAM (`make usb64`, and `make usb` at 32 bit).** A key
  made like an installed disk booted and stayed without a shell: the kernel
  reads ATA disks, not USB, and the USB drivers are on the disk it cannot
  read. Now the key starts with a 1.44 MB floppy image (the shape of `make
  installa`): the BIOS boots it as a floppy, the loader copies it into RAM
  and the kernel mounts its root there; the USB drivers start from it, and
  `fetta.drv` mounts on `/sistema` the rest of the key, where the whole
  system is. The RAM root is lost at power-off. Tried in QEMU, not yet on a
  real machine.
- **64-bit EX-OS: a command-line system.** Fourth stage done. The libc, the
  shell, 78 commands of `/bin` and 20 drivers are the SAME sources as the
  32-bit version compiled at 64 (`make utente64`), with the libc linked into
  each program. The CD `dist/exos64.iso` boots to the shell with keyboard,
  mouse, PCI and network (e1000, DHCP, ping), installs to disk with
  `install` and boots from the disk. Signals, threads and `__thread`
  variables work at 64 bit. Tried in QEMU, not yet on a real machine. The
  ExWin desktop is there too (19 programs and the graphic server, linked
  statically) and so is the `netinst_64` repository. Since 0.249 the
  **compilers** too: `tools/gcc-exos/cross64.sh` builds the `x86_64-exos`
  cross toolchain (GCC 17, binutils 2.44, C and C++ with libstdc++) and the
  native gcc, g++, binutils, GNU make and NASM that run on EX-OS; `make
  tools64` puts them on `dist/exos64-tools.iso`, `toolinst` installs them,
  and `make netinst64` publishes them. In QEMU a C and a C++ program (with
  exceptions) are compiled and run inside EX-OS 64-bit. Sound, FreeBASIC,
  OpenSSL and Exilla are still missing at 64 bit. The
  32-bit version stayed identical, instruction by instruction, in the kernel
  and in all 181 sources of libc, libraries and commands.
- **Desktop: memory and start-up (pm 0.020).** A menu entry may say how much
  memory it wants (`ram=2048`) and the menu warns before starting it on a
  machine with less. The Settings window switches the clock and the volume
  icon of the bar on and off.
- **Exilla: the scroll bar can be seen.** It was Android's, a thin thumb,
  white on white: it is the classic one now, with arrows and ExWin's greys.
  The `exilla` package has to be published again.
- **The network is no longer held back by TCP's window (`ip.drv` 0.009).**
  The receive window was 4 KB: towards a server 50 ms away that meant 80 KB/s
  at most, whatever the line. It is 63 KB now, taken only by the connections
  that use it, and segments arriving out of order are kept instead of being
  asked again. `ip.drv -w KB` makes it smaller. In QEMU a megabyte goes from
  3.6 to 0.3 seconds; the gain on a real line is to be measured on the PC
  with `scarica -i`.
- **ExEditor writes documents (0.008).** In RTF documents: a tool bar of
  icons, a ruler in centimetres with indents and tab stops to drag, Formato >
  Paragrafo and Pagina, line spacing, page layout with page breaks; the
  Visualizza menu switches bar, ruler and page layout. The `exrtf` library
  now has indents, tab stops, spacing and paper size, read and written in
  RTF. **Word 6 and 95** `.doc` files open (`lib/exrtf/doc95.c`) and are
  saved as RTF; Word 97 and later do not. The .doc reader was tried on
  hand-written files and compared with LibreOffice, not on files from a real
  Word. The second scroll bar in text mode is gone.
- **Two small items from the queue.** The desktop background accepts a
  photograph: the toolkit (0.017) read only the first 256 KB of the file, now
  the whole of it. In the file manager (0.013) the splitter between tree and
  list can be dragged, and the width is kept in
  `$HOME/.exwin/config/filemgr.cfg`.
- **Exilla is a repository package (stage 8 of the Firefox port).**
  `netupdate -install:exilla` downloads it to `/exwin/app/exilla` (browser,
  launcher, icons: 290 MB) and writes its entry in the desktop menu, in the
  new **Internet** category where EXBrowser has moved too;
  `netupdate -remove:exilla` removes files and entry. `netupdate` 0.027: a
  package may have its own file list (`pacchetti/exilla.txt`, so that
  `-check -yesall` does not bring Exilla to machines that never asked for
  it), files above 16 MB are published and downloaded in parts
  (`firefox.p000`...) resuming from the missing part, and the catalogue key
  `menu` becomes a line of `applicazioni.txt`. The program manager (0.019)
  holds 48 entries instead of 16: the base system already filled them all.
  `firefox` is published
  stripped: 192 MB instead of 274. `make netinst` puts it in the repository
  by itself; `exagonx/pubblica.sh` and `verifica.sh` know lists and parts.
  Tried in QEMU against the repository built here (not the published one);
  still to be tried on a real machine.
- **EXBrowser: Yahoo's results in place, and Bing's open.** On Yahoo the
  results column ended up to the right of the tabs and past the edge: a block
  that does not fit beside a float now drops below it, and a `min-width`
  wider than the window no longer pushes the block out of the page (there is
  no horizontal scrolling: what goes out is not seen). On Bing every result
  led to a blank page: the click-through page redirects from `<body
  onload="...">`, and the `load` event started at the document root and
  never met the body.
- **EXBrowser: CSS background images.** Logos and icons of most sites are
  the BACKGROUND of an empty element: `background-image` (also inside
  `background`), with `background-repeat`, `-position`, `-size`, and `height`
  / `min-height` giving the box a size. The address is relative to the sheet
  it is written in, not to the page. Yahoo's logo now shows. Two faults found
  and fixed: a `;` inside `url(data:...;base64,...)` ended the declaration
  half-way (Yahoo's sheet goes from 2652 to 2856 rules read), and a page with
  a timer lost ALL its style if the recalculation fired while an image was
  downloading. Not yet: `data:` images, backgrounds on inline elements.
- **EXBrowser: lazy-loaded thumbnails.** Image-heavy pages no longer put the
  address in `src`: they keep it in `data-src` and a script moves it when the
  picture scrolls into view. That script does not run here, and
  wallpapers.com and pixels.com had no thumbnails. `<img>` now takes its
  address from `data-src` (or `srcset`) when `src` is missing or a
  placeholder. A button made of one picture is named after its `alt`. Still
  open: CSS backgrounds (Yahoo's logo), the WebP format, and the layout of
  those pages.
- **The full-screen button.** In the title bar, between "minimise" and
  "close", a third button makes the window fill the screen down to the
  taskbar, and pressed again puts it back; Alt+F10 does the same. The window
  server (`wserver` 0.011) does it for every resizable window, so no program
  was touched. Trying it showed that the file manager, at every resize, moved
  its two lists up over their headers: fixed.
- **Downloaded tools are found without help.** `netupdate -check -yesall`
  installs the whole system, compilers included, in `/exos`; but it left the
  `PATH` of `/boot/kernel.cfg` alone, and `gcc` was "command not found" on a
  machine that had it on disk. Now at the end of `-check`, if the tools are
  there and the PATH does not name them, `toolinst -c` writes it (new:
  configuration only, with a copy in `kernel.cfg.bak`); it takes effect at
  the next boot. And exide (0.025) picks the compiler root by itself: `/exos`
  if it is there, otherwise the CD - it was fixed at `/cdrom/exos`.
- **The volume panel.** In the taskbar, next to the clock, there is a speaker
  icon: a click opens `exvolume`, one row for every output and every input of
  the card and two sliders per row, left and right channel (a checkbox links
  them). The driver declares the entries: `hdaudio.drv` 0.005 gives each
  output jack a converter of its own, so the volumes really are one per jack,
  and lists as inputs the microphone, line and CD that the codec can mix into
  the outputs (they start at zero). Cards with only a master volume have one
  entry, "Volume". Choices live in `$HOME/.exwin/config/volume.cfg` and the
  desktop restores them at every start (`exvolume -applica`); from a console,
  `audio -mix`. In QEMU: one output, left at 0 and right at 78, and the left
  channel of the recording is silent. The five outputs and the inputs of the
  ALC888 are to be tried on the PC.
- **The audio player and the sound library.** `explayer` (Start > Lettore
  audio, or a double click on a `.wav` or `.mp3` in the file manager) plays a
  list of tracks: previous, play, pause, stop, next; a bar that shows where
  the track is and can be dragged to any point; three counters, time elapsed,
  time left and the total of the list. The sound is not inside the player:
  `exsuono.so` (`lib/exsuono`) does it, and any program can open it. For a
  sound after an action `exsuono_avvia_file("/exwin/sound/x.wav")` is enough,
  and it returns at once; the program manager uses it for the intro when the
  desktop starts; the checkbox "Suono all'avvio della scrivania" in Start >
  Impostazioni turns it off. Found on the
  way: `audio` did not return to the prompt at the end of a track (it waited
  for the card to consume the last bytes, less than one block, which a card
  never takes) and kept the card busy; and in the toolkit a focused button
  could not be pressed from the keyboard in any program: the space bar now
  does it (exwin.so 0.016). Tried in QEMU with the emulated HD Audio, from
  the keyboard. On the real PC it is still to be listened to.
- **MP3.** `audio track.mp3` plays an MP3 and `audio -w track.mp3 track.wav`
  converts it to WAV. The decoder is `minimp3`, public domain (CC0), copied
  as it is into `lib/terze/minimp3` and built without SIMD for the Pentium
  MMX. Tried in QEMU by converting the intro in `exwin/sound`: the samples
  produced inside EX-OS differ by at most 1 in 32768 from those of the same
  decoder on the development PC, and match the original WAV to 99.97%.
  Listening on the real PC is still to be done.
- **The start menu from the keyboard.** The Windows key or Ctrl+Esc open it
  from any window; up and down arrows to choose, right (or Enter, or space) to
  enter a category, left or Esc to leave it, Enter or space to start, Esc to
  close. The Windows key is a new key for the keyboard driver too
  (`KBD_K_WIN`). Tried in QEMU.
- **USB mouse and keyboard on OHCI controllers.** `ohci.drv` (0.003) knew only
  sticks, and a USB mouse is low speed: on a board whose slow controller is an
  OHCI (NVIDIA, SiS, ALi) it did not exist, and the system looked for a PS/2
  mouse. A "boot" HID is now recognised and served through the `mouse` service
  (or by handing keys to `kbd`), as `uhci.drv` already did. Tried in QEMU with
  a USB mouse on OHCI: `mouse -n 6` reads the movements and the button; the
  USB keyboard and the real PC are still to be tried.
- **Two network cards, one cable.** `netdetect -c` picks the card that has the
  cable: it asks the drivers with the new option `-l` (`nforce.drv`,
  `rtl8169.drv`). Before, "the added one" won, cable or not.
- **A second network card and the support medium.** `/dev/rtl8169.drv` (0.001)
  for the Realtek PCI Gigabit cards RTL8169/8169S/8110S/8169SB/8169SC, written
  for the card put in the test PC; QEMU does not emulate it. Confirmed on the
  machine (RTL8169SC): `dhcp` gets the address and `ping 8.8.8.8` answers in
  60 ms. `make support` creates `dist/support` and
  `dist/support.iso`: drivers and programs to add to an installed system, from
  a stick or a CD, with the program `aggiungi`, which copies them without
  asking and starts sticks and network in `/boot/autoexec.sh`. With two cards
  `netdetect -c` picks the added one; `netdetect -c <word>` chooses by hand.
  Tried in QEMU from the installed disk: after `aggiungi` and a reboot the
  network starts by itself (e1000).
- **USB sticks** were not recognised on that PC: the EHCI driver misread
  64-bit controllers, and the drivers now say in full what fails. With the
  fix the report came back on a stick.
- **The probe floppy** (`make sonda`) no longer built: it is back to reading
  the hardware only, with 470 KB free for reports.

### More processors, stages 1 and 2 (kernel 0.237 and 0.238)

**tested on hardware** (Core 2 Quad Q9650, NVIDIA MCP73 chipset: four
processors found from ACPI, the three extra ones with their timer running and
messages arriving) **and in QEMU** (`tools/prova_smp.sh`: 1, 2 and 4
processors, with ACPI and with the MP table alone, also under KVM; emulated
two-socket Pentium and Pentium II) — at boot the kernel looks for the
processors in the ACPI tables (MADT) and, where there are none, in the
MultiProcessor table of the two-processor boards of the Nineties (dual
Pentium, dual Pentium Pro). It wakes the extra ones one at a time and takes
them to protected mode with the kernel's tables (**0.237**). Each one switches
its own local APIC on, has a timer of its own at 100 beats a second and
receives messages from the other processors; the APIC sits in a page every
process sees, so a system call can send one too (**0.238**).

`hwinfo` has a PROCESSORI section: how many, from which table, and for each
one whether it is in use, waiting or silent; for the waiting ones it measures
over half a second whether the timer runs and whether messages arrive.

! **EX-OS still works with one processor.** The others are ready but run no
processes: that is stage 3, one lock on the kernel, and it is where the gain
comes. Then finer locks. Devices stay on the PIC towards the boot processor:
the I/O APIC is for spreading them, and comes later. On a machine with one
processor — and on anything without a local APIC — nothing changes: the
kernel reads a few bytes of the BIOS and goes on.

Should boot stop on a board with several processors: `smp = 0` in
`/boot/kernel.cfg` makes the kernel count them without waking them.

### exide: miniatures, pointer, non-modal code; and tiscali.it opens

**to be tested on hardware, tested in QEMU** — in exide the tools panel shows
a miniature of each control and a sentence describing it; after a control is
placed the mouse goes back to the pointer; a double click puts the cursor
inside the function; the source window is no longer modal. `make netinst`
now publishes up-to-date development headers (after `netupdate` exide
generated code that did not compile). EXBrowser opens sites that in TLS 1.2
only have RSA with AES-CBC, such as www.tiscali.it.

### Four games: EXKlondike, EXSpider, EXMajong, EXGO

**to be tested on hardware, tested in QEMU** — in Start > Giochi: the classic
solitaire, Spider with one, two or four suits, the mahjong solitaire (every
deal can be won) and go on 9x9, 13x13 or 19x19 against the computer or
between two people. Cards, tiles and stones are drawn by program, each game
has its own icon, and choices and games won are kept in the profile.

### The ExWin API is in English, and exide is consistent

**to be tested on hardware, tested in QEMU** — ExWin's functions, messages,
styles and types have English names (`ex_create`, `ex_set_text`,
`EXM_CLOSE`, `ExWindow`...); the Italian names remain as aliases, and
programs already compiled keep working. In exide a control's name is the
variable to use in code (`Button1`, no longer `h_Button1`), events are
`Button1_Click()` and the like, and old projects still open and build.
Name table in `tools/exwin-inglese/mappa.txt`.

### Firefox in an ExWin window

**tested in QEMU** (`tools/exilla/prova-finestra.sh`) — the seventh stage of
Exilla: Firefox opens in a real window of the graphics server, with tabs, the
address bar and the page, and receives mouse and keyboard. To get there EX-OS
got a new `malloc` (free lists by size: the old one walked the whole heap on
every call), a stack aligned for SSE code, and wserver 0.009, which accepts
pixels from any thread of the program. Picture in
`tools/exilla/tappa7-finestra.png`.

### Firefox draws its first page inside EX-OS

**tested in QEMU** (`tools/exilla/prova-gecko.sh`) — the sixth stage of
Exilla, the port of Firefox: `firefox --headless --screenshot` opens a local
page and saves what it drew (text, bold, italic, coloured boxes, a line
written by JavaScript). Diary and picture in `tools/exilla/leggimi.md`. The
seventh stage — a real window in ExWin — is under way.

### Kernel 0.228–0.236: what Firefox found

**tested in QEMU** — fixes that matter to every program with threads:
- **0.236**: anonymous memory (`mmap`, `sbrk`) is given on first access, not
  on request: Firefox goes from 405 to 300 MB. Two races between the threads
  of one program, which made a stack disappear under Firefox once every few
  starts: a new page table is installed with interrupts off, and two threads
  created at the same moment no longer get the same slot. In the libc
  `time()` and `clock_gettime()` read the CMOS clock once and then count from
  the timer (Firefox asks the time 1.7 million times in a quarter of an hour:
  that was 209 seconds of port accesses).
  **Firefox's real times**, measured from its own start and not from power-on
  (QEMU with KVM, 2 GB): window after 4 seconds, start page after 8, a local
  page 0.1 seconds after Enter. The «65 seconds» written below also counted
  the boot of EX-OS.
- **0.235**: ext2 reads and writes the contiguous blocks of a file in one
  command, and the sector cache (from 64 KB to 1 MB) keeps the metadata
  instead of the data: Firefox's window arrives 10 seconds earlier (65
  seconds after power-on instead of 75, in QEMU).
- **0.234**: `mmap` with `MAP_FIXED` over pages already mapped frees them
  first (they were lost): Firefox's JavaScript JIT needs it.
- **0.233**: `ftruncate` on an open file and 256 open files in the system
  (was 64): Firefox's SQLite databases (WAL mode too).
- **0.232**: 128 open files per process (was 32): Firefox opens more and
  could not find its fonts.
- **0.231**: 128 threads per process (was 64) and 192 processes in the
  system: Firefox with a real window uses more than 63.
- **0.230**: the threads of a process each had a *copy* of the heap
  boundary, and `sbrk`/`mmap` from different threads handed out the same
  addresses. The address space now belongs to the process. A page table born
  from a `PROT_NONE` mapping no longer stays the kernel's, and `PROT_NONE`
  reserves address space without using RAM until `mprotect` opens it.
- **0.229**: the main thread's stack is reserved for 8 MB.
- **0.228**: `fstat` gives the file's real identity (SQLite needs it).
- In `libc.a`: `malloc` with a lock and 16-byte alignment, `arc4random`
  (ChaCha20), a fuller `shm_open` (with `SHM_ANON`), `mmap` of a file,
  `getpid` the same in every thread.

### The floppy has room again

**tested in QEMU** — `help` and `kbprova` (and `/boot/help.txt`) now live on
the CD only: the floppy was down to 512 free bytes and now has 64 KB. From
the floppy, `help` shows the shell's fallback help; with the CD mounted there
is `/cdrom/bin/help`. The diagnostic floppies carry `kbprova` themselves.

### Selecting and copying text in EXBrowser

**tested in QEMU** (`tools/prova_selezione.sh`) — drag the mouse over the
page's text, the selection turns blue, Ctrl+C copies it and Ctrl+V pastes it
in ExEditor or exide. Ctrl+A selects the whole page. For this, mouse
coordinates outside the window (left or above) now reach applications as
negative numbers: before, they became huge ones.

### The pointer over links

**tested in QEMU** (`tools/prova_passaggio.sh`) — over a link the status bar
shows where it leads, and the page gets `onmouseover` and `onmouseout`. The
window server sends button-less movement only to windows that ask for it
(`ex_mouse_passaggio`), like X's event mask. Handlers written in attributes
(`onclick="..."`) are real functions: `this` is the element and
`return false` cancels what follows.

### EXBrowser and Wikipedia

**tested in QEMU** (`tools/prova_wiki.sh`) — on a long article, links after
the 2048th were drawn but did not open: the limit is now 8192. Images are
fetched when they are about to enter the window, not all at the start (one
Wikipedia article: network time from 49 to 7 seconds). Still to do:
`display:grid`, `:has()`, generated content (`::before`) and the script and
layout times.

### Progressive JPEG

**tested on the host** (`tools/prova_jpg.sh`, against ImageMagick) —
wallpapers and web photos saved as progressive JPEG now open, in the browser,
the image viewer and as the desktop wallpaper.

### ExEditor, pop-up menus, tabs

**tested in QEMU** (`tools/prova_menu_chiudi.sh`) — the editor is now called
ExEditor (`/exwin/bin/exeditor`). The right-click menu closes with Esc or a
click outside, and the desktop no longer turns grey while it is open. The
tabs' X is a red button.

### ExEditor writes RTF

**tested in QEMU** (`tools/prova_rtf.sh`) and on the host (`rtfprova`,
`rtfvistaprova`, and with LibreOffice) — an `.rtf` file opens in ExEditor
with its styles, and File > "Nuovo documento RTF" makes an empty one. Above
the text there is a format bar: bold, italic and underline (showing the
style under the caret), typeface, size, colour and the four alignments;
there are also the Formato menu and Ctrl+B, Ctrl+I, Ctrl+U. It saves RTF,
which WordPad and LibreOffice open. Undo and find are not there yet in RTF
documents.

### exide

**tested in QEMU** (`tools/prova_exide_autoaggiorna.sh`) — scroll bars in
the source, every window resizable, and an "Autoaggiorna Proprieta" item
(Strumenti) saved in its configuration: leaving a box applies the property
without pressing Applica. A click in the box now puts the caret where it
lands (exide used to take the focus away), and a form wider than the canvas
no longer covers the properties.

### Profile folders

**tested in QEMU** (`tools/prova_desktop.sh`) — the first time the desktop
starts, the profile gets the Documents, Images and Media folders, each with
a link on the desktop; deleting the link removes only the link, and says so.

### toolinst

**to be tested** — `toolinst` makes the programs it installs executable:
before, only root could run `gcc` or `fbc`.

### `dlopen` and `dlsym`

**tested in QEMU** (`tools/prova_dl.sh`, 11 out of 11) - a program linked
with `libc.a` can open an EX-OS library by name on demand
(`dlopen("exzip.so", ...)`), find its functions with `dlsym` and call them;
if the library is not there, `dlerror` says why. An arbitrary ELF `.so` is
not loaded: EX-OS libraries have a table of their own, and Firefox links
statically. With this the first stage of Exilla (the system) is done.

### POSIX shared memory

**tested in QEMU** (`tools/prova_shm.sh`, 16 out of 16) - `libc.a` has
`shm_open`, `ftruncate` and `mmap` on that descriptor, on top of the EX-OS
shared memory zones: two programs open the same name and see the same
pages, even with the long names Mozilla uses. A zone does not grow after it
is born and `O_EXCL` does nothing. Firefox (Exilla) needs it.

### The graphics no longer flicker

**tested in QEMU, to be judged on real hardware** - the flicker came "with
the load", worst in big programs like EXBrowser. There were three causes.
The server read a window while the program was still drawing in it: now
every window draws into a buffer of its own and the server only gets the
finished rectangle (Windows' double buffering, Wayland's *commit*). The
pointer blinked: the server composes into a copy of the screen in RAM and
then copies it to the screen in one go (`exwin -noombra` goes back). And
every handled message redrew the whole window: the desktop repainted every
two seconds, EXBrowser redrew the page at every timer tick and every mouse
move. A program can now say "nothing changed" (`EX_NON_RIDISEGNARE`). With
the desktop idle the server composes one frame a minute, where it did two
or three a second; `exwin -conta` also says who asks for updates.

### Signals are really delivered, and there is `mprotect`

**tested in QEMU** (`tools/prova_segnali.sh`, 23 out of 23) - since kernel
0.227 a program linked with `libc.a` can install a handler with
`sigaction`: a bad pointer, an invalid instruction or a division by zero
call the handler instead of closing the program, with the address and the
registers, on an alternate stack too (`sigaltstack`); the handler may change
the registers and the program resumes from them. `raise`, `kill` and
`pthread_kill` reach the right thread, and there are `sigprocmask`,
`sigsetjmp` and `siglongjmp`. `mprotect` makes a page read-only or
untouchable. Firefox (Exilla) needs it. The floppy's `libc.so` has no room:
there `signal` and `raise` stay as they were.

### BSD sockets

**tested in QEMU** (in C 23 out of 23, in Rust 9 out of 9) - `libc.a` has
`socket`, `connect`, `bind`, `listen`, `accept`, `send`, `recv`, `poll` on
sockets and `getaddrinfo` with DNS, on top of the EX-OS IP stack (kernel
0.226). IPv4 only. They are for ported software: Rust (`std::net`) and
Firefox.

### Rust's `std` runs inside EX-OS

**tested in QEMU** (`tools/rust-exos/prova-std.sh`, 29 out of 29) - a Rust
program with the real standard library, compiled on Linux, uses files,
directories, time, threads, `Mutex`, `Condvar` and channels inside EX-OS
(kernel 0.225). It is the second stage of Exilla, the Firefox port.

**At 64 bit too** (14 October 2026): `EXOS_ARCH=x86_64 tools/rust-exos/prova-std.sh`
builds the same program for the new target `x86_64-unknown-exos`
(`tools/rust-exos/x86_64-unknown-exos.json`, linked with `x86_64-exos-gcc`) and
runs it in the 64-bit system: 29 out of 29. The C structures Rust repeats
(`stat`, `pthread_*`, `sigaction`...) are now checked against the C compilers
of both architectures at every build (`tools/rust-exos/std/verifica-abi.py`
writes the checks; a size or offset that differs stops the compilation). It
found two: `pthread_attr_t` is twice as large at 64 bit, and `struct lconv`
lacked its last six fields at 32 bit too. This is Rust as a cross compiler
from Linux; a `rustc` that runs inside EX-OS does not exist yet at either size.

### The browser starts at 32 MB too

**tested in QEMU** - at 32 MB EXBrowser sometimes did not start ("LIB:
pagina non allocata"). It was not memory: two programs asking for the same
shared library at the same time stole each other's slot in the kernel's
loader while the first waited for the disk. Kernel 0.224 reserves the slot
before reading, and whoever comes later waits.

### ExJs has regular expressions

**tested in QEMU and on the host** - the ExJs engine reads `/.../flags` and
has `RegExp`: classes, groups (named too), alternation, greedy and lazy
quantifiers, backreferences, `(?=` and `(?!`, the flags g i m s y; and with
them `exec`, `test`, `replace` and `replaceAll` (with `$1`, `$<name>` or a
function), `split`, `match`, `matchAll`, `search`. An expression that would
run for ever stops with an error instead of freezing the page. With regular
expressions the browser's prelude runs under ExJs too. Lookbehind is missing
(`make prova-exjs`, 492 tests).

### Tabs: in the editor, in exide and in the browser

**tested in QEMU** - the editor opens several files, one per tab (`edit
a.txt b.txt`, Ctrl+N, Ctrl+O); Ctrl+Tab moves between tabs, Ctrl+W closes
the chosen one and asks if it was modified. In exide the project's file
window keeps several sources in tabs. EXBrowser opens links in a new tab
(`target="_blank"`, Ctrl+click, Ctrl+T) or in a new window (Shift+click,
Ctrl+N, the right button on a link); background tabs keep their address and
reload when you come back. The tab bar is a toolkit control, available to
every program (`tools/prova_edit_schede.sh`, `prova_exide_schede.sh`,
`prova_nav_schede.sh`, `prova_nav_finestra.sh`).

### ExJs reads today's JavaScript

**tested in QEMU and on the host** - the ExJs engine (QuickJS stays the
default) reads `let` and `const`, arrows, classes with `extends` and
`super`, `` `${}` `` templates, destructuring, spread, `?.`, `??`, `**`,
`for..of` and labels, and has `Object`, `Array`, `Map`, `Set`,
`call`/`apply`/`bind`, the newer array and string methods, `toFixed` and the
`Math` functions. Numbers print as in every other engine (`0.1 + 0.2` is
`0.30000000000000004`, `1e21` is `1e+21`) and `for..in` gives keys in
creation order. Regular expressions and Promises are still missing, and
objects are not reclaimed (`make prova-exjs`, 448 tests;
`tools/prova_es2015.sh`).

### ExJs: `throw`, `try`, `switch` and prototypes

**tested on the host** - the ExJs engine (QuickJS stays the default) has
`throw`, `try`/`catch`/`finally` and `switch`; `new F()` inherits the
methods of `F.prototype`, and `instanceof` works. `Error`, `TypeError`,
`RangeError` and the others exist, and the engine's own errors can be caught.
A script stopped for running too long cannot. Reading a property of
`undefined` still gives `undefined` instead of throwing (`make prova-exjs`,
342 tests).

### The right button, dragging, and file associations

**tested in QEMU** - the right button opens a menu. On the desktop: New
folder, New file, Paste, and on an icon also Open, Rename, Copy, Cut, Delete.
The file manager has the same items; there several rows can be chosen
(Ctrl+click, Shift+click) and dragged onto a folder on the left: a window asks
whether to copy them, move them or leave them. A file that is not a program
opens with the program it belongs to (`/exwin/lib/tipi.txt`): from the file
manager, the desktop and the shell, where `nota.txt` opens the editor
(`tools/prova_tasto_destro.sh`; Ctrl and Shift with the mouse cannot be tested
in QEMU).

### Pennello writes

**tested in QEMU** — Pennello has a Text tool (key T): click where the text
starts, type it, and it goes into the picture in the chosen colour; the width
buttons choose its size (12, 16, 24 or 36 pixels). It is undone like any
other stroke (`tools/prova_pennello_testo.sh`).

### Pennello, the paint program

**tested in QEMU** — `/exwin/bin/pennello [file]`, in the Start menu: pencil,
brush, eraser, spray, fill, colour picker, line, rectangle and ellipse (empty
or full), four widths, zoom from 1x to 8x, mirror, rotate, invert colours,
resize, **undo and redo**. It **opens** BMP, PNG, JPG, GIF and ICO and
**saves** PNG and BMP — a JPG opened and saved says so first and offers the
same name as `.png`. It writes a copy next to the file first and then
renames it: a failed save leaves the old file in place.

Undo does not photograph the picture at every stroke: each operation leaves
only the **rectangle** it touched in a pool taken at start (a quarter of the free memory), and undoing **swaps** it
with the picture — so the same record is also the redo. The PNG and BMP
encoders are new (`lib/eximg/scrivi.c`), and eximg now reads BMP in all its
forms (`lib/eximg/bmp.c`). Tested on the host against ImageMagick
(`tools/prova_scrivi.sh`) and in QEMU by drawing with the mouse
(`tools/prova_pennello.sh`). The icon is provisional.

### EXBrowser lays out the page

**tested in QEMU** — EXBrowser understands the CSS that lays out a page
instead of putting everything in one column: `width`, `max-width` and
`min-width` (percentages too), `margin: auto` to centre, `float` with text
flowing beside it, `display: inline-block` and `display: flex` in a row (with
`flex-grow`, `flex-wrap`, `gap`, `justify-content` and `align-items`),
`clear`, `position: relative`, and off-screen hidden text no longer shows. On
Wikipedia the infobox sits on the right with the text beside it, and long
articles no longer stop at 1 MB: the main page holds 3. An old bug is
fixed too: white text came out black (`make prova-excss`,
`tools/prova_disposizione.sh`).

### Searching Wikipedia

**tested in QEMU** — Wikipedia's search box is shown and works: "roma" +
Enter opens the article, "canale grande" + the Search button opens the
results page. The bug was in the transport: URLs with a path over 512
characters were cut, and Wikipedia's stylesheet arrived wrong. The limit is
now 1024, and a longer URL gives an error instead of asking for something
else.

### Calctor as an adding machine

**tested in QEMU** — with the Cronologia box on, Calctor becomes an office
adding machine: the = key goes away, + and - become two tall keys, and each
adds (or subtracts) to the total and shows it at once. `12 * 3 +` finishes
the product and adds 36; `+` again prints the subtotal on the tape.

### The mouse wheel

**tested in QEMU** — the wheel scrolls the page in EXBrowser and, in every
ExWin program, the lists, text areas and scroll bars under the pointer: three
lines per notch. It scrolls what you are looking at, not the window with the
focus. For now it works with PS/2 mice (including the one QEMU emulates and
many laptops); USB and serial mice do not send the wheel yet
(`tools/prova_rotella.sh`).

### A fast mouse no longer freezes the desktop

**tested in QEMU** — moving the mouse quickly while drawing in Pennello froze
all of ExWin. Two bugs: Pennello's line routine never reached the end of some
segments, and the window server, delivering a move to a program that was not
reading, waited up to ten seconds. Mouse moves are now delivered **without
waiting** (kernel 0.223, `IPC_SENZA_ATTESA`): a hung program only slows
itself down. Clicks and keys still all arrive
(`tools/prova_pennello_veloce.sh`, `tools/prova_linea.sh`).

### gfedit: F5 and BASIC INPUT

**tested in QEMU** — a BASIC program started with F5 from gfedit now shows
the `INPUT` prompt and reads the keyboard: gfedit hands it the console while
it runs, and Ctrl+C stops it (`tools/prova_runbas.sh`).

### ExJs: `Date` and `valueOf`

**tested in QEMU** — the ExJs engine has `Date`: `new Date()`, `Date.now()`,
`Date.UTC`, `Date.parse`, the getters and setters, `toISOString`,
`toString`, `toLocaleString` and `JSON.stringify` of a date. The browser
supplies the time, and since 16 November 2026 the zone too
(`exjs_fuso_metti`, from the libc's `localtime`: kernel 0.340); before, it
was all UTC. Objects in
arithmetic go through `valueOf`: the difference between two dates is a
number, which is how pages measure time. Tested on the host
(`make prova-exjs`, 307 checks) and in EXBrowser with both engines
(`tools/prova_date.sh`).

### ExJs: implicit `toString` and `join` without a limit

**tested on the host** — with the ExJs engine (QuickJS stays the default)
`String(object)`, `'x' + object` and `join` call the object's `toString`:
`String(location)` is the address. `join` no longer stops at 511 characters,
and the tests written first found three more bugs that were fixed (nested
arrays, long separators, an array containing itself) (`make prova-exjs`,
`make prova-exdom`).

### Forms to local pages, and the image button

**tested in QEMU** — a `file:` address with a query (`page.html?x=1`) opens
the right file instead of looking for one with the question mark in its name:
a GET form sent to a local page now arrives, and the page reads
`location.search`. And `<input type="image">` sends the clicked point instead
of zero (`tools/prova_modulo_immagine.sh`).

### `onclick=` runs even without a `<script>`

**tested in QEMU** — a bug fix: the JavaScript engine was opened only for a
`<script>`, so a page with nothing but inline handlers (`onclick=`,
`onchange=`, `onload=`) ran none of them (`tools/prova_onclick.sh`).

### Animated GIFs move

**tested in QEMU** — in EXBrowser and in the Immagini viewer. eximg composes
the frames — position, transparency, disposal, the loop starting again — and
says how long each one stays; the clock belongs to whoever shows the picture.
Tested against ImageMagick frame by frame (`tools/prova_gif.sh`) and
photographed while it changes (`tools/prova_gif_anima.sh`). ExWin's wake-up
runs at most five times a second: a very fast GIF runs slower.

### A click in a page's text box puts the caret there

**tested in QEMU** — a click inside a page's text box or text area used to
give it the focus and leave the caret at the end; now it goes between the two
letters nearest to the click (`tools/prova_cursore.sh`).

### EXBrowser understands em, rem and %

**tested in QEMU** — `font-size: 1.5em`, `margin: 2em`, `padding: 0.5rem`,
`font-size: 120%`, and the keywords `small`, `large`, `larger`: until now
lengths were pixels only and everything else was dropped. A relative length
is resolved at the end of the cascade — font size against the parent, the
rest against the element's own size — and the test measures it in pixels on
screen (`tools/prova_bordi.sh`, `make prova-excss`). Percent margins are
still taken on the window width.

### EXBrowser draws CSS borders, and padding

**tested in QEMU** — `border`, `border-top` and the other sides,
`border-width`, `border-style`, `border-color`, `padding` and the `margin`
shorthand with one to four values: blocks are drawn with their box and the
content is inset. Before, borders existed only for tables with `border=`, and
no CSS shorthand was read at all — not even `margin: 0 auto`. Borders of
inline elements and CSS borders of tables are still missing
(`tools/prova_bordi.sh`, `make prova-excss`).

### Immagini, the picture viewer, and PNGs of every kind

**tested in QEMU** — `/exwin/bin/immagini [file]`, in the Start menu: fits
large pictures to the window, "1" for 100%, + and - from 10% to 800%, and
PgDn / PgUp to move to the other pictures of the directory. From the file
manager a double click gets there: the rule is in `/exwin/lib/tipi.txt`,
**"these extensions open with that program"**, a file of the system and not
of the program. Along the way eximg's PNG reader learned **every bit depth
(1, 2, 4, 16) and Adam7 interlacing**: it used to read 8 bits only, and a
one-colour PNG did not open. Tested against ImageMagick on 92 files
(`tools/prova_png.sh`) and in QEMU (`tools/prova_immagini.sh`).

### Ctrl+C on the text console asks, then stops

**tested in QEMU** — in line mode Ctrl+C asks `[Ctrl+C] Fermo "textline"
(PID 20)? s/n` and stops the program only on "s". At the prompt it empties
the line and the prompt comes back; a program in raw mode (gfedit) gets it as
a key. Who to stop was already said by the shell: the kernel (0.221) now keeps
it per console, and the keyboard driver reads it with `SYS_CONSOLE_CTRLC`
(216). Together with Ctrl+Alt+Del this completes the "keys that stop things"
task (`tools/prova_ctrlc.sh`, `tools/prova_tasti_sistema.sh`).

### Searching Wikipedia, and @media rules

**tested in QEMU, on the real network** — "Search does nothing" was not the
search: it was the TCP table of `ip.drv`, full after one Wikipedia page, with
dead slots that never came free. Now they do. EXBrowser evaluates `@media`,
`@supports` and `@layer` rules instead of skipping them (578 out of 964 in
Wikipedia's sheet), and with them `visibility`, `:checked` and `<label>`. The
page is still laid out in one column: `width`, `float`, `padding` and `flex`
are missing.

### Calctor, the calculator

**tested in QEMU** — `/exwin/bin/calctor`: normal, scientific and programmer
(32 bits in base 2, 8, 10 and 16), a four-line display and the tape in a
window of its own, which can be saved as text. What you type is an
expression, with precedence: `2 + 3 * 4` gives 14. Along the way the toolkit
got side menus, `ex_abilita()` and `ex_dlg_testo()`, and the limit of
controls per program went from 64 — which made `ex_crea` fail silently — to
192 (`tools/prova_calctor.sh`).

### The desktop: the profile folder, the drives, the log

**tested in QEMU** — on the left the icons of `$HOME/desktop` (a shortcut is
a text `.lnk`), on the right every mounted drive: pm notices by itself, even
a `mount` typed by hand. The wallpaper can be placed (corner, centre,
stretch, tile). The **System log** is no longer one screen but a 32 KB ring
in the kernel, with the time and the PID on every line
(`tools/prova_desktop.sh`, `tools/prova_registro.sh`).

### The editor finds and replaces

**tested in QEMU** — Find (Ctrl+F), F3 and Shift+F3 for next and previous,
Replace one or all. In the toolkit **Shift+Tab** now really goes back, and
the focused button shows it (`tools/prova_edit_cerca.sh`).

### Archivi opens tar files, and the file manager renames

**tested in QEMU** — Archivi opens and creates `.tar` and `.tar.gz` with the
same code as `/bin/tar` (`lib/extar`, compiled into both). In the file
manager, **Rename** with F2 (`tools/prova_tar.sh`, `tools/prova_filemgr.sh`).

### `runbas`: QBASIC programs run on their own

**tested in QEMU** — `runbas myprog.bas` runs a program with the `gfbasic/`
interpreter, and gfedit launches it with **F5**. The maths functions the libc
lacks (SIN, EXP, ^...) are the x87's (`tools/prova_runbas.sh`).

### Program paths in a file

**to be tested on an installed system** — `/boot/percorsi.txt`: the shell
appends to the PATH the directories it finds there, and netupdate writes its
own when it installs a package in a new place.

### HTTPS: from 23 to 28 sites out of 30 — AES-GCM, P-256 and TLS 1.2

**tested in QEMU, on the real network** — of the seven sites out of thirty
that did not open, one was the certificate chain (fixed this morning) and the
others were TLS. The client now has:

- **AES-128-GCM** next to ChaCha20 (`lib/excrypt/gcm.c`, on top of the Wi-Fi's AES);
- key exchange on **P-256**, **in constant time** (`lib/excrypt/p256.c`, not
  `excurva`, which is for public numbers only), asked for by the server with a
  **HelloRetryRequest** — which used to be an error;
- **TLS 1.2**, the modern half: ECDHE with AES-GCM or ChaCha20, RSA-PSS,
  PKCS#1 v1.5 and ECDSA signatures, Extended Master Secret, and the
  "DOWNGRD" check.

Poste, Corriere, Gazzetta and Istat open. The two left (Stack Overflow and
eBay) open TLS and then answer 403: a robot block of theirs. Tested on the
host (`tools/prova_gcm.sh`, `tools/prova_p256.sh`: thousands of cases against
Python's `cryptography`) and against `openssl s_server` (`make
prova-cliente-tls`, 20 cases).

### The Download window, in the toolkit

**tested in QEMU** — EXBrowser's downloads run in a process of their own
(`scarica -avanza`), and the browser stays free to browse. The **Download**
window opens by itself, shows percentage, size, average speed and time left,
closes without stopping anything and comes back from **Strumenti > Download**;
**Ferma** removes the half file. It lives in the toolkit
(`lib/exdlg/scarichi.c`, with `ex_guarda_fd` in exwin), so any program made
with exide can use it: see the exide manual, "Scaricare file"
(`tools/prova_download.sh`).

### EXBrowser asks "open or download", and Archivi takes directories

**tested in QEMU** — a link to a file that is not a page (a ZIP, a program, an
image) is no longer laid out as garbage: EXBrowser asks **Apri con Archivi**
(or with the editor), **Scarica** or **Annulla**. It notices from the name,
before downloading, or from the server's `Content-Type` when the name says
nothing. The download goes to disk as it arrives, without the 1 MB ceiling of
pages (`tools/prova_apri_scarica.sh`).

In **Archivi** there is **Comandi > Aggiungi cartella...**, and `zip
archivio.zip cartella` takes the whole tree too: every directory has its own
`name/` entry, so empty ones come back out on extraction (`tools/prova_zip.sh`,
step 6).

### Certificates: the chain stops at the first root, and more can be added

**tested in QEMU, on the real network** — before changing anything it was
measured (`tools/prova_certificati.sh`): of thirty common sites EX-OS opened
23, and **only one** was a certificate problem. www.amazon.it sends at the end
a *cross-signed* copy of the DigiCert root, signed by an old, retired VeriSign
root; `excert` required the last link sent to be signed by one of our roots,
and refused it. Now the chain stops at the first root in the store, as the big
browsers do: Amazon opens.

The other six were not certificates: three servers speak only TLS 1.2 (our
client only 1.3), two do not accept ChaCha20 or x25519, one blocks robots.
They are written down in `@EXBROWSER-CERT`.

And **CAs can be added**: **File > Aggiungi un certificato...** in EXBrowser,
from an address or a file; who it is and its SHA-256 fingerprint are shown
before saying "Mi fido". They go into `$HOME/.app/exhttp/certi.pem` and apply
to every program that opens `https`, `scarica` included — tested by
`tools/prova_certi_aggiunti.sh`.

### The browser is called EXBrowser

**to be tested** — `/exwin/bin/browser` becomes `/exwin/bin/exbrowser`, at
version 0.003: the name was chosen by its user, and it changes everywhere it is
a name rather than a word — the window title, "About", the Start menu entry,
the icon (`exbrowser_64.ico`), the manual (`/exwin/doc/exbrowser.html`) and the
data in `$HOME/.app/exbrowser/`.

! **THE OLD DATA MOVES BY ITSELF**: at the first start `$HOME/.app/browser/`
becomes `$HOME/.app/exbrowser/`, with settings, cookies and cache. If it
cannot — a home on FAT, where "exbrowser" does not fit in 8.3 — the old one
keeps being used, and it says so: an old name is better than being logged out
of every site.

### Icons: a toolkit API, and the desktop menu that uses it

**tested in QEMU** — `ex_icona_apri` / `ex_icona_disegna` / `ex_icona_metti`
live in `exwin.so`, that is, in what every graphical program already links:
icons belong to everybody, not to one program. The real weight — decoding PNG,
JPG and ICO — stays in `eximg.so`, which is opened only in front of the first
icon that is not a BMP.

! **An icon is not an image drawn once**, which is why it has functions of its
own: a menu is repainted every time it opens, and with `ex_immagine()` that
would be ten file reads and ten decodes each time. It is opened once, kept, and
the last rendering (size + background) stays ready.

! **The scaler really was needed.** Icons are born at 64 and 128 pixels, a menu
entry is 24 tall. It **averages** the pixels that collapse into one: taking the
middle one, on a four-times reduction, throws away fifteen pixels out of
sixteen and thin edges disappear in patches.

! **And `eximg` was throwing the alpha away.** The code said so: *"the 1-bit
mask is skipped... the day [the server] can blend, that is where it will be
fetched from"*. That day was this one — what blends is not the server but the
toolkit — and without alpha the icons came out as squares of pure background:
invisible, that is, "they do not load" while they were being drawn perfectly,
entirely transparent.

In the **Avvio** menu: the icon before the name, and **categories** that open
to the side. A slash in the name is enough to make one — `Strumenti/Editor` —
and they are declared nowhere else.

### ZIP archives: one library, one command and one window

**tested in QEMU, and by a foreign reader** — `lib/exzip` knows about ZIP and
knows nothing about windows; `/bin/zip` and `/exwin/bin/archivi` call the same
nine functions.

```
zip a.zip one.txt two.txt        create
zip -l a.zip                     list
zip -x a.zip /disk/out           extract
```

It writes "store" and also reads **deflate**, because the hard part was already
there: `lib/eximg/inflate.c` has been decoding DEFLATE for months for PNG, GIF
and the fonts.

! **The test that counts is the one by whoever did not write the format**: the
archive EX-OS makes is opened by Info-ZIP's `unzip -t`. An archiver that
re-reads its own archives only proves it is consistent with itself.

### Archivi: a real table, and an archive that builds itself

**tested in QEMU** — separate **Nome** and **Percorso** columns, a click on
a header sorts (another reverses), the borders between headers can be
dragged, a scroll bar. Every file or directory added leaves the archive
complete at once: `lib/exzip` can reopen a finished archive and add to it
(`ex_zip_riapri`). **Opzioni**: compression (none, fast, normal, best) and
default extension, in `/exwin/config/archivi.cfg`.

### Minimize, and the taskbar of open programs

**tested in QEMU** — every window has a **«_»** button next to the close
button, and the bottom bar shows the open programs with their icon. A click
on an entry restores a minimized window, exactly where it was and as large as
it was, or brings forward one hidden behind the others. The window server
keeps the list and sends it to the taskbar by itself; programs did not have
to change a line. `tools/prova_riduci.sh` measures it in pixels.

### tar, gzip and gunzip

**tested in QEMU, and by outside readers** — one program, `bin/tar/tar.c`,
answering to three names. It is static: the DEFLATE of `lib/exzip` and the
inflate of `lib/eximg` are compiled into it.

```
tar czf a.tgz folder             create (z = gzip)
tar tf a.tgz                     list
tar xf a.tgz -C /disk/out        extract (gzip is recognised by itself)
gzip file / gunzip file.gz
```

It reads GNU tar archives with long names too, in GNU and pax format.
`tools/prova_tar.sh` has its archives opened by GNU tar, `gzip -t` and
Python, and has EX-OS open archives made by GNU tar.

### The login page no longer gets covered by the boot messages

**tested in QEMU on an installed disk** — `login` waits for the console to go
quiet (up to 1500 ms, measured) before printing the name prompt, and listens to
the keyboard while it waits: whoever is already typing waits for nothing.

! **The `waitpid` was there, and it waited for the wrong thing**: half of
`/boot/avvio.sh` is lines ending in `&`, and those processes are
**grandchildren** — children of the script's shell. When `waitpid` returns they
are alive, they hold the console and they have not spoken yet.

### EX-IDE's new project picks where, and remembers it

**tested in QEMU, over two boots** — Ctrl+N opens the file dialog with the tree
and the **"Nuova cartella (Ctrl+N)"** button; home is asked of `HOME` and the
last directory used lives in `$HOME/.app/exide/`.

! **The button lives in the dialog, not in the program**: `ex_dlg_salva` has it
for everyone, and the ZIP archiver — written a few hours later — found it ready
without doing anything.

### `wserver` uses the 2D engine where there is one, and draws itself where there is not

**tested in QEMU for the software path, on the metal for the protocol** — the
window server asks the card for large fills when a 2D engine is there, and does
them with MMX when it is not.

! **And it does not ask for privileges: it asks for a rectangle.** The engine is
driven with `mmio_map` and `ioport_bind`, which are a driver's. `wserver` lost
those privileges **on purpose** on 19 August 2026: it was called
`/dev/wserver.drv` only to get `mmio_map`, and that name kept graphics out of
multi-user — `/dev` is root's, so an ordinary user could not run the server.
Putting it back among the drivers to go faster would be a month backwards, and
would hand it the *wide* capability instead of the narrow one.

So a **service**, not a library:

```
drivers/accel/accel_proto.h   the contract, and it belongs to neither side
sis.drv -2dservizio           registers 'accel2d': FILL, COPY, INFO
sis.drv -2dchiedi             tests it FROM OUTSIDE, the way wserver uses it
```

`/boot/avvio.sh` starts it (written by `hwconfig`), because only the system can
execute things in `/dev`. On a machine that is not a SiS the command **exits
silently**: no card, no service, no line.

! **The software path is the NORMAL path, not a fallback.** On VESA, on the
generic framebuffer and inside QEMU nobody registers the service, `ipc_lookup`
finds nothing, and filling is done with MMX at 377 MB/s — the bus limit for
writing. In QEMU the boot line says exactly that:

```
wserver: nessun motore 2D, riempio da me con MMX
```

! **The protocol carries operations, not pixels**, which is what makes it
affordable: one IPC round trip measured on the Acer — whole background, 480000
pixels — is **under a millisecond**, and filling the screen costs milliseconds.

! **And there is a threshold, because the engine saves half the time, not all
of it.** The message must be paid for out of *half* the rectangle's cost. At
4096 pixels the saving is 21 µs, less than the message: a net loss, and that was
the first draft's threshold. At 32768 the saving is 165 µs, and the whole
background is worth 2500.

! **Waiting for the reply uses `ipc_scegli`, not `ipc_recv_timeout`**, and that
is the most important line of the work. This server's rule is written above
`mouse_chiedi()`: «one place reads the mailbox». A `recv` that takes any message
eats the clients' requests — it has happened, and the symptom was «the server
does not answer», one time in three. `ipc_scegli` filters, and **while it waits
it drains** the kernel queue onto the shelf instead of letting it fill: the
mailbox is four messages deep, and when it is full every `ipc_send` towards the
server fails — including the delivery of a keystroke.

! **What is left is a single measurement:** proving that `wserver` really uses
it on the real machine. The `servite` counter in `AccInfo` exists for that. And
the gain to expect is the **fill one (1.9x)**, not the copy one: the compositor
does no screen-to-screen copy, because the clients' areas live in system RAM.
The 14x is only reachable by changing the compositing strategy.

### The SiS 2D engine draws: 14x on screen-to-screen copies

**tested on the real machine, from cold** — the 2D accelerator of the Acer
Aspire 3000's SiS 6330 works. After a clean reboot, with no bring-up command
beforehand:

```
sis2d: motore acceso - 65536 KB di memoria video, coda a 0x03f80000
  il riempimento e' giusto, bordi compresi.
  la copia e' identica all'originale.
  la sovrapposizione e' gestita dal motore.

operazione                   CPU     motore   guadagno
riempire                     377 MB/s    734 MB/s   1.9x
copiare schermo->schermo      25 MB/s    356 MB/s  14.2x
```

! **The line that counts is the second.** Filling the screen the CPU already
does at the limit of the bus (see `fbprova` further down); copying screen to
screen costs it a **read** from the framebuffer, which on this card is four and
a half times slower than a write. The engine does it inside the card, without
the pixels crossing the bus even once. That is exactly what the compositor does
when it moves a window or scrolls a terminal.

**It was two bits, and the diagnostic had been printing them from day one:**

| register | bit | name in sisfb | what it turns on |
|---|---|---|---|
| SR20 | 0x01 | `SIS_MEM_MAP_IO_ENABLE` | the register window |
| SR1E | 0x40 | `SIS_ENABLE_2D` | the engine |

Step 4 of `-2ddiagnosi` showed «SR1E = 0x20, SR20 = 0xa0» for as long as that
code has existed, and those numbers had ended up in the reports among the facts
«established on the real machine». They were two **measurements**, and nobody
read them as two **absences** — while five explanations were tried and closed.

! **And the order is not negotiable**, because the step that was missing in the
middle is the one that hung the machine:

```
1. SR20 bit 0            open the window
2. Q_BASE_ADDR = base    WHERE the engine reads its commands from
3. SR27 0x1F, SR26 0x01  threshold and queue RESET
4. WRITEPORT <- READPORT empty queue
5. SR1E bit 6            THE ENGINE, last
6. SR26 = 0x22           queue in MMIO mode
```

Right after the window opens `Q_BASE_ADDR` reads **zero**: turning the engine on
there means starting it fetching commands from address zero of video memory and
writing wherever those commands say — a bus master off on its own. The machine
stops and no longer answers even a ping. It happened, once, and it is why step 2
is there now.

! **The base is computed, not picked**: `CR79` bits 7-4 give the megabytes of
shared memory (64 on the Acer) and the queue goes in the last 512 KB. If that
measurement is not recognised, `sis2d_apri()` **gives up** and leaves the engine
off.

! **The bring-up is done by `sis2d_apri()`, and only if needed** — that is, if
`Q_STATUS` reads all ones. If the window already answers, somebody else turned
it on: redoing the sequence would mean resetting a queue that may be working.

! **`wserver` does not use it yet.** The gain is there and the compositor is not
taking it: that is the next step, and it lives together with narrowing the dirty
regions.

### The clock can be set: kernel 0.218 and `/bin/date`

**tested on the real machine** — ever since it existed, August 2026, the EX-OS
CMOS clock could only be **read**: there was `SYS_TIME` and no twin of it. That
was not a theoretical hole. The Acer Aspire 3000 used for testing read **2005**,
and every file it uploaded to an FTP server arrived dated «Feb 9 2005»: the only
way to fix it was to enter the BIOS.

    date                        mercoledi' 16 settembre 2026, 16:09:20
    date -d                     2026-09-16
    date -t                     16:09:30
    date -set-date:2026/09/16   the date  (root only)
    date -set-time:17:52:30     the time  (the seconds can be left out)
    date -ntp[:SERVER[:PORT]]   the time from the network, NTP (root; also -npt)
    date -fuso[:+1,ue]          the zone that turns NTP's UTC into local time

`SYS_TIME_SET` (213) calls `rtc_write()`, and it is **root's, like `mount`**:
whoever moves the time changes the date of every file anybody else will write,
and with it `netupdate -check`'s judgement about what is newer.

! **Writing has one trap more than the three of reading**: you do not write
while the chip is counting. If the update falls in the middle of the six
registers, the chip overwrites half of what you have just put there. The `SET`
bit of register B stops the count for the duration of the write.

! **There is no `time` command, and that is deliberate**: on any Unix `time
command` *measures* how long a command takes to run. Spending that name on
printing the clock would mean not having it the day it is needed. The details —
the format that is preserved, the century register, the 2099 limit — are under
**[`date`](comandi.md#date--what-time-it-is-and-putting-it-right)**.

On the metal: the Acer went from Thursday 10 February 2005 to Wednesday 16
September 2026, written and read back, and the date survived a power cycle.

### A bare `ls` also says when and what

**tested in QEMU** — `ls` used to print two things, the name and the size. The
date was already there, but only under `-d`, `-md` or `-l`, that is, only for
whoever knew they existed; and the type had to be inferred from the trailing
slash on the name. The two commonest questions in front of a list of files are
«how old is it?» and «is it a folder?».

```
ex-os:/> ls
data        ora    tipo    dimensione  nome
2026-09-16  18:10  <DIR>            -  BOOT
2026-09-16  18:10  <FILE>      270376  KERNEL.BIN
```

! **And it costs one `stat()` per entry**, which the bare mode did not do
before: on a floppy that is felt. So the old behaviour has not gone away, it
lives under **`-s`**, and that is the mode to use on a slow disk or in a large
directory.

! **There is no creation date**, and that is not a choice: the directory entry
FAT, ext2 and ISO 9660 hand to the VFS keeps **one** date/time pair, and
`struct stat` indeed sets `st_ctime` and `st_atime` equal to `st_mtime`.

### USB sticks get ejected, not yanked: `eject`

**tested in QEMU, the whole round trip** — `automount` already mounted them by
itself under `/USB/DRIVE0`; the other direction was missing. The driver serving
a disk sits inside `blk_attendi()` and **stops watching the ports**: pulling the
stick left a mount point answering errors, and putting it back produced nothing,
because nobody was looking.

    eject                  what can be removed
    eject /USB/DRIVE0      unmount and withdraw

It unmounts whatever sits on top and then **withdraws** the device
(`SYS_BLK_ESPELLI`): the driver's wait returns `-ENODEV`, it goes back to the
port loop, and the same stick put back in is picked up again. The order cannot
be reversed: a device withdrawn while still mounted does not disappear, it stays
FAULTY — which is why the syscall refuses with `-EBUSY`.

! **And it uncovered an old defect that could not be seen before**: the `ehci`
control QH was still pointing at the previous stick's address, and a
freshly-plugged device answers only address zero. With one stick for the whole
life of the process it never showed; now that the driver goes back to watching,
the second stick is the first to pay for it.

### A remote session that goes neither deaf nor mute: `telnetd` 0.008

**tested on the real machine** — two different defects, both found on a laptop
at the other end of a real network, neither reproducible in emulation on the
first try.

*The deafness*: while `tcp_scrivi()` waited for its own result, `attendi()`
**threw away** the messages it was not looking for — including the keys typed at
the other end. And the stack delivers to whoever booked, **consuming the
booking**: with the delivery thrown away, the session never made another one.
The symptom: the prompt appears and from then on nothing responds.

*The muteness*: `ipc_recv_timeout(..., 0)` does not mean "do not wait", it means
**wait forever** — and the mailbox can be empty even when `poll` said otherwise,
because between the two there is someone else fishing. The loop stopped there,
and since `telnetd` serves one session at a time, from that moment port 23
accepted connections without sending a byte.

### A half-finished update must not leave a dead machine

**the failure really happened; the protection is written and still to be proven
in the field** — programs call the libc **by name**, and that produces an
asymmetry that decides everything:

| | |
|---|---|
| OLD binary + NEW libc | works: the old names are still there |
| NEW binary + OLD libc | **nothing starts**: one name is missing |

An update interrupted between the two leaves the machine in the second case: it
boots, the network is fine, and there is not a single command left to fix it
with — `scarica`, `dhcp`, `ipcfg`, `netupdate` all answer "the shared library
does not have the function ...". Hence three things:

- **`netupdate` 0.021**: two passes over the list, shared libraries first and
  everything else after; and if a library **does not arrive**, nothing else is
  touched and it says so. The machine stays old and alive.
- **`/bin/soccorso`**: static, with the libc compiled in like the drivers, so it
  runs even when nothing else does. It puts `/lib/libc.so` back, taking it from
  the server and checking size and hash as it streams.
- **`dist/fixsys.img`** (`make fixsys`): a bootable rescue floppy with `sh`,
  `install`, `mount`, `disk`, `cp`, the libc and the keyboard drivers. It is
  built with `RAMDISCO=1` because it boots from a USB drive, where the BIOS can
  read and the kernel cannot.

### Big files over lines that drop: resuming

**tested on the real machine** — `cc1plus` is thirty-seven megabytes, and at
forty kilobytes a second that is a quarter of an hour of open connection: it
drops more often than not. Two measurements of the same file, 33,306,298 bytes
and then 37,550,104: different numbers, so not a ceiling but a drop.

Now `exhttp` declares a body shorter than promised instead of returning it as a
success, and knows how to ask for `Range: bytes=N-`; `netupdate` resumes the
half-finished `.new` instead of throwing it away, re-chewing the hash of the
bytes already written. And whoever asks for a piece **checks that a piece is
what arrives**: a server that ignores `Range` answers 200 with the whole file,
and appending that to half a file would be worse than the original fault.

### `ftpswap`: a directory and an FTP server, kept in step

**tested on real hardware on 16 September 2026** — `ftpswap /mydir` keeps a directory in step
with an FTP server: what is born on one side appears on the other, what dies on
one side dies on the other, and on a conflict the newer one wins while the loser
is kept aside as `<name>.prima`.

Five tests on the Acer against a real FTP server: the `.cfg` asked for and
written 0600 on the first pass, the tree replicated both ways, a file changed
on the server and read back on the machine, a 3000-byte binary that went there
and back **byte for byte identical**, deletion propagating both ways, and a
real conflict whose loser was found in its `.prima`.

The piece that decides everything is the **journal**: without memory, a file
present on one side only is always a new file to copy, and deleting becomes
impossible. And the journal keeps the dates of **both** sides, because on EX-OS
`utime()` changes nothing: a freshly downloaded file carries today's date, and
comparing the two clocks would send it up and down forever.

The FTP client ended up in `lib/exftp` — MLSD, MDTM, MFMT, PASV and PORT — with
`lib/exuser` as the precedent: two programs speaking FTP are two copies that
drift apart.

### NASM on the tools CD, and the other syntax

**tested inside EX-OS** — the CD carried `as` and `ld`, that is the chain the
compiler uses without anybody looking at it. Now it carries **NASM** too, and
it is not a duplicate: they are **two languages**.

| | `as` (GNU) | `nasm` |
|---|---|---|
| syntax | AT&T | Intel |
| made for | receiving `gcc`'s output | being written by a person |
| | `movl $4, %eax` | `mov eax, 4` |
| | `.ascii "..."` | `db "..."` |

! **And above all: this is an operating system.** Whoever learns to write one
starts from sixteen bits and a boot sector, and that stuff is written in NASM
ninety-nine times out of a hundred — including `boot/stage1.asm`, EX-OS's own
boot sector. A system that can compile its own C but cannot assemble an
`org 0x7c00` is crippled exactly where it should be strongest.

**It is the smallest port done so far — two lines — and the reason becomes
clear by looking at what NASM does *not* have: a target.** It produces every
output format (`elf32`, `bin`, `coff`, `macho`) always, and the choice is made
by whoever runs it with `-f`: there is nothing to teach it about EX-OS, because
`nasm -f elf32` already emits exactly what our `ld` links. All that was missing
was for it to **run here**:

```
autoconf/helpers/config.sub   'exos' among the accepted systems
nasmlib/path.c                __exos__ among those with Unix paths
```

> The second one showed up as an honest and, luckily, loud error —
> `path.c:204: 'separators' undeclared`. NASM picks its path style from the
> compiler's macros, and for a system it does not recognise it takes
> `PATH_UNKNOWN`, where `separators` is not defined at all. **The right line was
> not to make our GCC claim to be Unix** — it is not — but to say there that
> EX-OS has Unix-shaped paths: the slash as the only separator, no notion of a
> volume. That is true, and it fits in one line.

**There are two tests because they prove two different things.**
`prova-nasm.asm` is the twin of `prova.s` (which is for `as`): the very same
thing said in the two syntaxes, which is the shortest way to learn the
difference.

```
nasm -f elf32 /cdrom/prova-nasm.asm -o /prova-nasm.o
ld -o /prova-nasm /prova-nasm.o
/prova-nasm
Assemblato con NASM dentro EX-OS.
```

`prova-nasm16.asm` is the one that shows **why** NASM belongs on the CD:
sixteen bits, `org 0x7c00`, no linker and no operating system underneath. With
`ndisasm` the round trip comes back exact:

```
nasm -f bin /cdrom/prova-nasm16.asm -o /avvio.bin
ndisasm -b 16 -o 0x7c00 /avvio.bin
00007C0B  BE207C            mov si,0x7c20
```

`0x7c20` and not `0x0020`: that is `org` doing its job, and it is the thing
`ld` cannot do for you — there is no linker there to put the labels in the
right place. **`ndisasm` comes with it** and earns the megabyte it takes:
inside an operating system it is needed the first time you look at a boot
sector, or at the dump of a fault, without the source at hand.

> **And a breakage found along the way: the CD would not build any more.**
> `make iso` stops linking `/bin/provassl` with `libcrypto.a(o_str.o):
> undefined reference to 'errno'`, because as of today `errno` is no longer a
> global symbol but a macro calling `__errno_dove()` — and `libcrypto.a` was
> built before that. `tools/ricostruisci-bersaglio.sh --verifica` was already
> saying it at every `make iso` ("the libc has CHANGED since the last target
> rebuild"), but as a *warning*: that check looks at the shapes of types, not at
> symbols. **libcrypto has been rebuilt and the CD builds again**; the rest of
> the target — cc1, as, ld, fbc, the arithmetic libraries — is still the old
> one, and it is in `in_lavorazione.txt` as `@ABI-BERSAGLIO`.

### A thread's stack grows on demand

**tested** — a thread was born holding 64 KB of real RAM: sixteen pages
allocated and zeroed one by one, even for a thread that uses two hundred bytes
of stack. It was not an oversight, it was a price paid on purpose, and the
reason was written in the code: `page_fault_handler` could grow **one** stack —
the one in the current PCB — and faced with a missing page inside the thread
band it could not tell **whose** it was.

Now it can. Of a thread's slot only the TLS block and the first eight pages are
committed; the rest arrives when the thread really goes down, and stops at the
guard page below the slot. **Seven threads cost 980 KB instead of 1344**, that
is 140 each instead of 192 — and of those 140, one hundred and twenty-eight are
the task's *kernel* stack, which this work does not touch: the user stack went
from 64 KB to 12.

**The real question was not «how much», it was «whose».** Threads share memory,
so the one faulting inside a thread's stack may be **somebody else**: a thread
declares `char buf[16384]`, touches only its top and hands the bottom to a
companion — or to a `read()`. The bottom is not committed, the companion writes
there, and the fault arrives while *it* is running; its ESP says nothing about
that address, because it lives in another slot. As long as all 64 KB were
committed the case did not exist. That is why `pf_cresci_stack` became two
questions instead of one: **whether** the growth is legitimate and **whose**
the stack is, and only then `pf_cresci_pagine` commits the pages.

> **The «close to ESP» condition does not apply there, and it is not a
> surrender:** it would compare two different slots, that is a number without
> meaning. In its place there is an equally tight boundary — the address must
> fall inside the reserve of a **live** thread of the same group — and between
> one slot and the next the guard page remains, which no growth can step over.

**Two defects found by reading what was about to be touched**, both in
`proc_reap_zombie`:

- **sixteen pages lost for every thread that ends.** Slots are reused, but the
  pages of a dead thread stayed mapped until the end of the *process*: the next
  thread took the same slot and new pages were mapped over them —
  `paging_map_page` overwrites the entry silently — with the previous thread's
  data underfoot. Now the slot is taken down, and the test reads "reaped, 980 KB
  come back out of 980";
- **a page directory destroyed more than once.** It is freed "when nobody is
  left", and nobody was counted with `proc_gruppo_vivi()`, which does not count
  zombies; but when the group leader exits the threads become zombies *all at
  once*, and each was reaped holding the same pointer. The first destroyed the
  directory, the following ones walked it after it had been freed. **It is not
  proven** that this was the cause of the two rare defects already open — the
  panic inside `kfree`, the driver starting with a zero stack — but the shape
  is right: a bill that arrives elsewhere and much later.

**The tests are two new modes of `/bin/filiprova`,** and each of the three
parts of `pila` fails on its own: what a thread costs (the judgment line is at
160 KB — 128 of kernel stack plus *either* 64 of a fully committed slot *or* 12
committed little by little: a number in between does not exist), that it then
grows (forty calls of one kilobyte, five times what it was given), and that it
grows **at somebody else's hand**. `sfonda` goes down without end and demands
that the one who dies is the thread, on the guard page, with code -11, while
the process stays alive.

> **In the third part the waiting thread cannot call anything.** A `call`
> writes the return address *below* ESP, and the fault that follows commits
> everything between there and the part already live — that is, exactly the
> piece the test wants to leave empty. It waits spinning on a `volatile`
> variable. It is also why the case is rare in real life: a thread's live data
> always sits above its own ESP, and above ESP everything is already committed.

Two real defects, found while writing the test, stay declared: **a thread that
dies of a page fault does not take the process with it** (it dies alone, and the
program carries on, possibly with a lock held by someone who is no longer
there), and **the zombie of a thread nobody is waiting for is reaped by the
shell**, which returns to the prompt with the program still running.

### The «Cerca» box, and two boxes in the same bar

**tested, on the network, inside EX-OS** — searching already worked:
`html.duckduckgo.com` answers in plain HTML and the browser renders it. What was
missing was the *convenience* — you typed the engine's address by hand — and now
there is a **Cerca** box on the right of the bar: words, Enter, results.

There are three engines, chosen in **File > Impostazioni**: **duckduckgo**
(default), **wikipedia**, **marginalia**. **There are three because three
answer:** `google.com` sends ninety thousand bytes, three scripts and *zero*
result links inside the HTML — JavaScript builds the results, so no browser
without JS can ever see them — and Mojeek sends a Captcha. Listing them would
mean an entry that promises a search and returns an empty page.

**Enter does two different things, and the difference is the focus.** In a
toolkit text box Enter reaches the application as `EXM_TASTO` — the box lets it
through on purpose — but the message **does not say which box it came from**,
and only the toolkit knows where the focus is. Hence `ex_fuoco_chi()`, eight
lines: the alternative was guessing from which text had changed, that is,
getting it wrong the day somebody searches for the same thing twice.

> **And a toolkit defect that did not bite while the boxes were wide.** With the
> second box the address field shrank from 636 to 436 pixels, and on the first
> long page the defect was there in the screenshot: the address was **writing
> over the «Cerca» label**. `ex_scrivi` clips nothing and `CL_TESTO` never asked
> it to — the defect is not new, what is new is the first place where two
> controls sit that close. Now the box shows the **tail** and not the head,
> because its cursor is always at the end: whoever is typing must see what they
> are typing, not the beginning of an address they have already finished.

### The working directory belongs to both (and the environment already did)

**tested** — a `chdir` inside a thread is now seen by the others, and it is one
line: `filo->cwdt = capo->cwdt;` instead of copying the path. **It is the same
job `fdt` does for file descriptors**, with the same idiom: the PCB has the
`cwd` field and the `cwdt` pointer, which for a process points at its own field
and for a thread at the group leader's. The whole kernel uses `cwdt` — five
places in all — and **nothing changes between processes**: the directory stays
one per process, inherited from the parent at `spawn` as before.

**The reason is the same one that made the directory per-process, read
backwards.** Back then the defect was that `cd` inside one program moved every
other one; here it is that two threads **are one program**, and a function that
steps into a directory, opens a relative file and steps back does the right
thing or the wrong thing depending on which thread runs it — no error, just a
file opened in the wrong place.

**And the environment does not go through the kernel: that one was to be
checked, not built.** The list said "cwd and env are copied", and for `env` it
was not true: `environ` lives in `libc.so`'s data, which threads share because
they share the memory, and the PCB's `env[]` field is used by nobody. There was
nothing to fix; there was something to *look at*, which is not the same as
assuming it.

> **The test looks in both directions, and one alone would not do.** With the
> directory copied at creation, the "the main thread moves and the thread
> notices" direction would pass anyway whenever the thread is born *after* the
> change: it is the thread moving and the main thread having to see it that
> tells "shared" from "copied at the right moment". With the old copy put back
> for one run, both directions fail — and the environment passes in both cases,
> which confirms that half was never a kernel matter.

### Stopping a thread means asking it to

**tested** — killing a thread was already possible (the tid is a pid, and
`kill` works), but you **must not**: a thread killed wherever it happened to be
leaves the locks taken, files half open and structures as they were, and inside
a single process those are not its own — they belong to **everybody**. Now
there is the orderly way:

```c
while (!thread_devo_fermarmi()) { ...a piece of work... }
...release the locks, close what you opened...
thread_esci(0);
```

`thread_ferma(tid)` leaves a message, `thread_devo_fermarmi()` reads it where
the thread decides. **The kernel only does the two things that cannot be done
from outside**: putting the message where the thread will find it, and *shaking*
whoever is asleep — because a sleeping thread looks at nothing.

**Two words in the PCB, doing two different jobs.** `ferma` is the message and
it stays: a request read once is still true the second time. `scuoti` is the
shake and it **is consumed**, and it closes the one window this thing has:
between the moment the thread looks and the moment it falls asleep on a wait.
If the request lands in there the thread sleeps *after* having looked — the
same race as a lost wake-up, and the same cure: the asker leaves it written
that the next wait must not sleep, and `sys_attesa_dormi` finds it inside the
very `cli` that protects the expected value. One shake, not a "never sleep
again": a thread on its way out still has cleaning up to do, and with every
wait returning at once that cleanup would spin instead of sleeping.

> **And the test passed even without the thing it was supposed to prove** — the
> most instructive defect of the day, and it was *in the test*. With the shake
> taken out of the kernel for one line, the case meant to hit that window
> passed all the same: on a single CPU, creating a thread and stopping it right
> away always lands in one of the two easy cases — either the request arrives
> before the thread has looked, or with the thread already asleep. The case in
> between lasts a handful of instructions and **you never hit it by chance**.
> The cure is to widen the window on command instead of hoping: between the
> look and the sleep the thread yields the CPU and raises a flag, and the
> caller waits for that flag. Twenty races now cost **60-180 ms** with the
> shake and **20200 without** — twenty one-second deadlines, one per race — and
> the test fails. Before, the difference was zero.

**What it does not do, and it is written down:** the thread notices only where
it looks. A `semaforo_prendi` with no deadline is not a cancellation point, and
neither is a read from the keyboard or the network; whoever wants to be
stoppable there uses the timed variants. And reading the message costs a system
call: removing it would mean a word of ABI inside the TLS block, which is a
one-way decision nobody has measured yet.

### Condition variables and semaphores, on top of the sleeping wait

**tested** — the sleeping wait was the brick; now the two things you build on
top of it are there, and they are **eight libc functions, not one line of
kernel**: `condizione_aspetta` (plus the timed variant), `condizione_segnala`,
`condizione_segnala_tutti`, `semaforo_prendi` (idem), `semaforo_prova`,
`semaforo_lascia`. Both types are **a plain int**, like the lock:
`Condizione c = CONDIZIONE_ZERO;`, `Semaforo posti = 1;` — no init function,
which is the only shape you cannot forget to call.

**A condition variable is a counter of signals, and nothing else.** It does not
hold the list of who is waiting: that is already in the kernel, and it is the
queue of whoever sleeps on that address. Waiting is three lines — read the
counter, release the lock, sleep on that value, take the lock back — and **the
first one is the only one that matters**: between the release and the sleep
there is a window a signaller can walk through, and that signal would arrive
before there is anybody to wake. Having read the counter *first*, if somebody
signals in there the value is no longer that one and you do not sleep at all.
The window is not closed: it is made harmless.

> **Which is why you wait inside a `while`, never inside an `if`.** Waking up
> says "look again", not "it is here now": it can come from a signal, from the
> deadline, or because a signal had already gone by. Whoever checks once will
> eventually carry on with the condition false, and that is the defect that
> does not reproduce.

**A semaphore has no owner**, and that is not a licence: the one who releases
need not be the one who took it, which is exactly what a producer and a
consumer need — one consumes the free slot, the other gives it back. One cost
was left in, written next to the code: releasing always calls the wake-up, even
when nobody is asleep. The lock avoids that cost with its third state, but
there the number *is* the state of the lock, while here the counter counts
slots and has nowhere to put it. The way out exists (a second `dormienti`
field) and wants a new type in the ABI: **you do not pay for a new type for an
optimisation nobody has measured yet.**

> **The test is a one-slot queue, and it can fail in three different ways.** A
> thousand items between one producer and one consumer: with ten slots the two
> barely interleave and the test becomes almost sequential, with one slot each
> of the thousand items forces the other to wait. It watches the **sum**
> (losing one and reading another twice would give the same number of rounds),
> the **empty rounds** — and they must be *zero*, not "few": with a single
> consumer, whoever wakes always finds the goods — and the **stopwatch**, which
> is the witness for the empty rounds. Inside the wait there is a half-second
> deadline that is a *net*, not a way of working: without it a lost signal
> would be a machine stopped forever, and the test would not fail, it would
> just sit there. A thousand hand-offs cost between **20 and 60 ms** measured,
> one single deadline would cost 500: the judgement line sits at 400, well
> above the measurement and still able to tell the two apart.

### Threads: several flows inside the same program

**tested** — and the proof is not that the count adds up, it is that **without
the lock it does not**:

```
filiprova: 4 threads, 20000 rounds each
  with the lock   80000   expected  80000   exact
  without         20000   expected  80000   lost on the way
  hand-offs       80000   the threads really do interleave
```

Sixty thousand lost increments are four flows treading on each other in the
same memory. If the threads were fake — if `thread_crea` ran the function
inside the caller — that number would be 80000 like the other one, and the test
would have passed without proving anything.

**The difference between a process and a thread is one line: the page
directory.** `proc_create` allocates a new one, `proc_thread_crea` copies the
group leader's. Not one line of the scheduler was touched: same run queue, same
quantum, same `context_switch` — which already took CR3 as a parameter. And
`tgid` (the first member's pid) equals `pid` for a normal process, so all the
kernel that knows nothing about threads keeps working without a single `if`.

**File descriptors are shared by pointer, not by copy**: two threads opening
and closing files must see the same table. The PCB gained `fdt`, and the 153
occurrences of `->fds[` in the kernel became `->fdt[` with a mechanical
substitution — for a normal process `fdt == fds` and nothing changes.

**Stacks are not shared**: 64 KB per thread, in a band reserved for *every*
process at startup — even for one that will never make a thread. They are
addresses, not pages. The alternative (reserving it when the first thread is
born) would mean lowering the heap ceiling under memory the heap might already
have taken: either you refuse the thread, or you put its stack on top of
somebody else's data.

> **Whoever exits takes the group with them**, like `exit_group` on Linux and
> for the same reason: the other threads live in this process's memory, and
> letting them run while the address space goes away means code running over
> freed pages. Tested on purpose: a program that creates three endless threads
> and exits without joining them leaves the machine healthy and the prompt
> comes back.

**What is not per-thread, written down rather than discovered:** `__thread`
variables and `errno` are per *process* — the TLS block is shared. Giving each
thread its own means copying in the initial image from the ELF; zeroing it
instead would start a variable initialised to five at zero, silently. Between a
written limit and a wrong value there is no contest. And the lock spins yielding
the CPU: fine for a short critical section, not for waiting — a futex is the
next step.


**And then the per-thread TLS block.** In the first hour threads shared the
process's one; in the second that limit went too: **each thread has its own**,
at the top of its own stack — where those pages are already mapped and nobody
else can reach, which is also where glibc puts it. The initial image is **read
back from the file**, not copied from the leader's: copying that one would mean
starting the thread with another flow's *current* values — a half-updated
counter, a pointer to an object in use. The PCB gained the three `PT_TLS`
coordinates, and the executable is already open for demand loading.

> **The test starts from seven, not from zero**, which is the only way to tell
> "block copied" from "block zeroed": a zeroed block passes any test that starts
> at zero. Each thread checks it finds 7, writes its own number, yields twice
> and checks again; the main thread, at the end, finds its 42 untouched. What is
> left out is `errno`, which lives inside `libc.so` where `__thread` does not
> work — and it now has a written way out.


**And `errno` is per-thread too.** Inside `libc.so` you cannot write
`__thread` — there is no dynamic TLS — but the thread pointer can be *read*:
`%gs:0` holds a different number for each thread, good as a key into a
sixteen-slot table where the slot is claimed with `xchg` and not with "if it is
free then write it". That is why the TLS block is now made for *every* process,
even those without a single `__thread` variable: cut down to the TCB alone,
eight bytes in a page — without it that descriptor's base is zero and
`movl %gs:0` does not give a wrong value, it gives a page fault at address 0.

> **The defect that came out of it is worth more than the feature.** With the
> table in place, `close(999)` started answering `errno 0` on a call that
> always fails: **inside `libc.c` the word `errno` is not the macro**, because
> that file does not include `libc.h` — it says so at the top, it compiles
> without `-I lib/include`. `err_posix` was writing the global while the
> program read its thread's slot. And the test that caught it had been rewritten
> on purpose: the first version made the main thread fail with a call that
> answered zero, and zero never changes — it would have passed forever without
> testing anything.

**And the most instructive defect: a half-built task being run.** With
per-thread TLS added, the test program died *one time in three* with a page
fault at the entry of the thread function. The diagnosis came in a single run by
printing the numbers: the thread faulted **before its own creation line was
printed**, with the context `proc_create` had built for it — ESP at zero. In
between there was a `vfs_read`, that is, a call **that can block**: while the
group leader waited for the disk, the scheduler was running a thread that was
not finished being built. The rule that follows holds for any kernel: **between
creating a task and the moment it is ready there must be nothing that can
block.**


**And the wait that really sleeps.** `attesa_dormi`/`attesa_sveglia`: a thread
leaves the scheduler's queue and comes back when somebody calls it — by the
**address** it stopped on, not by pid, which is what lets a lock be just an
integer, with no queue of names to remember.

**The expected value closes the race**, and that is why the call takes three
arguments instead of two: between the moment a waiter looks at the lock and the
moment it falls asleep there is a window, and a wake-up arriving in there would
be lost — the thread would sleep forever. The comparison is done by the
*kernel*, with interrupts off. And the page is touched *before* turning them
off: reading user memory can trigger a page fault that wants the disk, and a
disk awaited with interrupts off is a stopped machine.

**The lock has three states** — free, taken, taken-with-sleepers — and the third
exists for whoever *releases*: without it they would have to call the wake on
every unlock, just in case somebody is asleep. With the 2, a releaser holding a
1 knows nobody is there: **with no contention the lock does not cost even one
system call.**

> **The test is a stopwatch, because nothing else tells them apart.** A wait
> that spins and one that sleeps look the same from outside. Two measurements
> with opposite outcomes are needed: with nobody waking and a 300 ms deadline it
> came back after **310 ms** — it slept; woken by a thread after 100 ms with the
> deadline at 2000, it came back after **100 ms** — the thread woke it, not the
> clock.

### The editor shortcuts, and something I had written wrong

**tested** — a line typed in the editor and only Ctrl+S pressed: the status line
says "saved", and the file read back from the shell contains it. It was the last
item on EX-IDE's list: the "Source" window's menu had promised Ctrl+S, Ctrl+C,
Ctrl+V, Ctrl+X and Ctrl+F since day one, and nobody had ever wired them.

**The toolkit does not eat them, on purpose.** In `exwin.c`, in the key path:
"for every other control a Ctrl+letter is an application shortcut and must not
be eaten" — the only exception is the terminal, where Ctrl+C is byte 3 and must
reach the pty. The Ctrls were already arriving; what was missing was someone
looking at them.

> **And what I had written in the manual was wrong.** Under "Text area" it said
> "with cursor, selection and clipboard (Ctrl+C, Ctrl+V, Ctrl+X)", as if the
> keys were the toolkit's doing. The toolkit provides the *functions* —
> `ex_area_copia/taglia/incolla` — and leaves the keys to whoever writes the
> program. The line now says so, and says how it is done: exactly what someone
> writing their own editor with EX-IDE needs.

**The repaint is manual, from the keyboard.** That is this job's trap: pressing
"Cut" in the menu makes the toolkit repaint the window as the dropdown closes,
so the changed text shows; from the keyboard nothing closes, and without an
explicit `EXM_DISEGNA` the text changes and the screen stays as it was. The two
paths go through the same functions and do not have the same surroundings.

### Cut and paste: a control moves between forms

**tested** — copied and pasted within the same form, then cut, form switched and
pasted: the drawing file shows the control moved under the other window, same
position and same name. It was the last big item left in EX-IDE, and its real
reason was not copying: it was that a control placed on the wrong form could
only be deleted and redone by hand over there.

**The drawing clipboard is not the system one.** It holds a *control*, not text:
ExWin's own clipboard carries characters and the editors already use it to pass
pieces of source around. Putting a control in there would mean inventing a
textual format for a rectangle and having it read back by whoever else writes
into it meanwhile. In the main window Ctrl+C talks about the drawing, which is
what that window is.

**The name and the id are not copied, they are made anew**: they are unique
across the whole project because they become `ID_...`, `h_...` and a function
name inside `finestra.h`, which is a single file. With a pleasant consequence
that was not aimed for — on a cut the name becomes free again and the control
takes it back: **a move renames nothing**.

**And the code is not copied at all.** The original's handler stays the
original's; the copy will get its own, empty, on the first double click. Copying
the body too would mean exide writing into `finestra.c` things nobody wrote —
the one rule this program never breaks.

> **Within the same form the pasted control shifts by eight pixels, in another
> one it does not.** Placing it exactly over the original would hide it: you
> would see one control and there would be two, and the click would always take
> the top one. In another form that spot is free, and it is exactly where you
> want it.

### Redo: the same function with the two stacks swapped

**tested** — undone, redone, and the case that matters most verified: after an
Undo, a new change discards the redo branch.

**What you undo is not thrown away, it is moved to the other side.** Two stacks
instead of one, and *a single function that swaps them*: `passo(from, to)` takes
the present, pushes it onto `to`, and restores the drawing on top of `from`.
Undo is `passo(back, forward)`, Redo is `passo(forward, back)` — two lines each,
and the day a field is added to the drawing there is one place to remember it.
For the same reason capture and restore became two functions instead of the
three `memcpy` blocks copied into the three places that use them.

**A new change discards the redo branch**, and that is the only rule this thing
needs: if after three steps back you draw something, that "forward" is a future
born of a past that no longer exists, and keeping it would mean a Redo that
restores a drawing which never existed. Every program does it this way, and this
is the reason — not habit.

> **The stack slides when full**, instead of refusing the new snapshot: the
> oldest step is the one needed least, and losing the most *recent* one would
> mean an Undo that does not undo the last thing done. Cost measured with
> `size`: exide's BSS goes from 140,384 to 261,888 bytes — a hundred and
> twenty-one kilobytes, the second stack of sixteen snapshots, zeroed memory and
> not bytes in the binary.

### Search actually works, and no browser port was needed

**tested** — live, over HTTPS: `html.duckduckgo.com/html/?q=exos` opens in the
EX-OS browser and shows the results, with titles, addresses and snippets.

The question was whether to port Firefox, or NetSurf, in order to search. The
answer came from five HTTP requests rather than an estimate — one per engine,
with EX-OS's real User-Agent:

| engine | what it answers |
|---|---|
| google.com/search | 200, 91,980 bytes, **three scripts and zero result links**: the results are built by JavaScript |
| mojeek.com/search | 200, `<title>Captcha</title>` |
| html.duckduckgo.com | 200, 33,784 bytes, **ten results in plain HTML** |
| marginalia, wikipedia | plain HTML |

**So NetSurf does not solve Google, and that is not its fault**: NetSurf does
not run JavaScript, and Google sends result HTML to nobody. Porting a
third-party engine — months for NetSurf, a second operating system for Firefox,
which without threads and without Rust does not even start — would not have
moved the actual problem an inch.

**Then the real defect.** The DuckDuckGo page arrived (TLS fine, `200, 31671
bytes, 738 nodes`) and the screen stayed blank. The status line also said "style
truncated", and that was the answer: the same page saved locally *without* its
stylesheet drew immediately. **DuckDuckGo's stylesheet is 105,607 bytes and the
cap was 24,576**: the browser read a quarter of it and stopped halfway through a
rule, and with half a stylesheet applied the page vanished.

The three numbers that actually mattered — 1652 selectors, 2207 declarations,
105 KB — against caps of 600, 2000 and 24 KB. Raised to 2400, 5000 and 160 KB:
they cost **284 kilobytes of BSS** on a program that already had 5.2 MB,
measured with `size` rather than guessed.

> **You can search from your own browser without impersonating anyone.** No
> Chrome-identical fingerprint was needed, no human jitter, no third-party
> engine: what was needed was an engine that answers in HTML, and a raised cap.
> And the third result DuckDuckGo returned was `github.com/exagonx/EX_OS` —
> this project.

### The layout leaves browser.c, and the proof is that you cannot see it

**tested** — the same page photographed before and after: ten rows of pixels
differ out of six hundred, from 582 to 591, and they are **the clock** in the
taskbar. Above that, nothing. First of the two steps towards a formatted-text
library: split the file before splitting the library.

```
browser.c            6749 -> 4824 lines
browser_impagina.c        1836 lines   (the layout, moved out of it)
browser_priv.h             222 lines   (the seam, which did not exist before)
```

**The machine was asked where to cut.** Before moving a single line I had a map
of the file built — a hundred and thirty-eight definitions, who calls whom, who
touches which global — and the layout group fell out by itself: twenty-eight
functions, 1588 lines, *contiguous*. By eye, over six thousand lines, it was
not visible.

And above all it produced the measure of the cut, which was the real question:
21 shared variables, 11 functions asked of the browser and **only 3 offered
back**. Outwards the layout is nearly closed; what ties it down are not the
calls but the variables — exactly the kind of tie you cannot see while
everything lives in one file.

> **Three script mistakes, all of the same kind.** For a one-line function the
> signature was cut at the *last* parenthesis, which sits inside the body: an
> open brace ended up in the header. A declaration ending in a comment instead
> of a semicolon swallowed the next line. And globals declared several per line
> were not seen at all. Every time: restore the file, fix the *script*, redo the
> cut from scratch — fixing the output instead of the script would have meant a
> cut nobody can reproduce, and this cut must be reproduced on the day of step 2.

### The EX-IDE manual becomes a page, with an index

**tested** — Help > Manual opens the browser on `/exwin/doc/exide.html`, and a
click on the index lands exactly on the paragraph. Twenty thousand bytes,
twenty-nine `id`s, fifty-six internal links.

**You do not rewrite a viewer**: it is the same decision by which "Directory"
does not rewrite a file manager but launches `filemgr`. The browser is there,
it lays out, colours and follows links, and already does so for the other nine
pages of the guide. The EX-IDE manual has become the tenth page of that set —
same navigation bar, same stylesheet, one row in the documentation index — and
the other pages' bars now name it.

**The examples are shared, and that is why the index was needed.** Swapping two
text boxes is as much a *Text box* example as a *Button* one; quitting with a
confirmation counts for *Check*, for *Button* and for "how you quit". Repeating
it under each would mean three copies to keep in agreement; putting it under
only one would mean whoever looks for the other never finds it. So the examples
all live at the end, one `id` each, and **every tool links to them** — and every
example says which tools it covers. It is the only structure where the same
thing is written once and reachable from every place you look for it; without
anchor jumping it would have been a list of titles and "scroll until you find
it".

> **The in-program manual stayed**, and that is why it was written: a manual
> that lives in a file is a manual that one day is not there — the `/exwin`
> component not installed, a CD half mounted, only the binary copied. It is now
> the second choice instead of the only one, and its first line says where the
> good one is. But they are two copies of the same text and will drift: the way
> out, written down among the open items, is to shorten the internal one to a
> reminder and leave the long text to the page.

**And the in-program manual became a reminder**, from 289 lines to 61: how to
start, the four files, the windows and the table of tools with their events.
The examples, the properties one by one and the menu live only in the page —
they are the long part, the part that drifts first. The exide binary loses
eleven kilobytes, and the reminder's first line says that if you are reading it
the page was not there.

### Anchors: a link that goes to a point in the page

**tested** — four cases inside EX-OS: an anchor in the same page, one that does
not exist, an address with a fragment typed in the bar, and a link that changes
page *and* lands on the paragraph. It was needed for the documentation: a long
manual with an index at the top, where you press an entry and find yourself at
the explanation.

The browser did not go there, and had been saying so for months in a comment:
"this browser cannot jump to a point inside a document yet; until the jump
exists, doing nothing is the most honest answer". Now the jump exists.

**The piece to restart from is found from the node, not from the text.** Every
laid-out piece already knows which document node it came from — a field added
back when a script needed to be told *where* a click landed — so the jump is
one walk over the tree (the element with that `id`, or an old `<a name>`) and
one over the layout, without laying the page out a second time. An anchor in
the current page reloads nothing: reloading in order to jump would mean a
network round trip, the tree rebuilt and hand-filled forms cleared, all to move
a scrollbar.

> **The defect needed a measurement, not a guess.** On the first run the jump
> landed two lines below the heading: it looked like a wrong margin, or the
> font baseline, or line rounding — three plausible guesses, all wrong. Instead
> of trying them I printed the numbers on the status line: `node 86, piece 152,
> y 870, scroll 0`. The piece found was the right one, it was the heading.
> **A piece's `y` is already in window coordinates**, not document ones: layout
> starts below the address bar, so scrolling to the piece's `y` puts that piece
> *behind* the bar and you see the line after it. With the numbers in hand it
> took two minutes.

### Undo: photograph everything, do not record what changed

**tested** — three edits of three different kinds, each undone, and at the end
the drawing file read back from the shell **identical to the starting one**.
Sixteen steps back, with Ctrl+Z or Edit > Undo.

**The whole drawing is photographed before every change**, instead of recording
what changed. The alternative means writing the inverse of each operation —
placing a control, deleting it, moving it, resizing it, changing one of its
eight properties, changing one of the form's four, adding a form, removing one
that takes its controls with it: nine inverses, each wrong in its own way, and
the wrong ones surface a month later. "Put everything back as it was" cannot be
wrong: it is a copy. And the drawing is small enough for that to make sense:
sixteen snapshots fit in about a hundred kilobytes of zeroed memory, which never
reach the binary.

**One photograph per drag, and only if something really changed.** A drag sends
dozens of events: photographing each one, a single movement eats all sixteen
steps and you go back half a pixel at a time. Photographing at the *start* of
the drag instead, a click that only selects would leave a step that does
nothing — and an Undo that does nothing is worse than no Undo, because whoever
presses it thinks it is broken. The photograph is taken at the first real
change.

**And the history does not cross projects**: opening another one and pressing
Undo would put the previous project's controls back on the form, with their
names and their ids — a drawing that never existed, ready to be saved over the
real one.

> **The shortcuts were labels.** The menus had promised Ctrl+N, Ctrl+O, Ctrl+S
> and Ctrl+Q since day one and pressing them did nothing: nobody had ever wired
> them. For Undo the shortcut matters more than for the others — you undo right
> after the mistake, hand still on the keyboard, not by opening a menu — so they
> were all wired at once. The ones in the "Source" window are still labels, and
> now that is written down where the missing things are kept.

### The handles can be pulled, and the manual actually explains

**tested** — inside EX-OS, pulling every kind of handle and reading back the
numbers that end up in the drawing file. Controls can be resized with the
mouse: the eight handles had been drawn since day one and were good for
nothing.

**The problem was not pulling them, it was grabbing them.** Half of every
handle falls *inside* the control, and the click looked for the control first —
the natural order: so a click on the corner started a move and the handle could
never be taken. Handles are now looked at first. And the little square you see
is 5 pixels — any bigger would cover the control — while the mouse target is
11: you aim at the square and grab it anyway.

**You pull an edge, not a size.** Pulling the left handle changes `x` **and**
width together, because the right edge must not move: changing the width alone
would make the control slide right while you drag it left. The same goes for
the limits — the minimum size stops the edge being pulled instead of shortening
from the other side, or the control would run away the moment it hit the
minimum.

**The in-program manual became a manual.** For every tool it now says what it
is for, which events it has and **which functions drive it** from `finestra.c`:
`ex_acceso`/`ex_accendi` for Check and Radio, the six `ex_lista_*`, the six
`ex_voce_*` that Combo and Tabs share, `ex_scorri_*`; plus the properties one
by one — what each becomes in the generated code — and two complete examples.
One was there: two boxes swapping their text, now with the reason the scratch
copy is really needed (`ex_testo_prendi` returns a *pointer* into the control's
text, not a copy). The other was missing: **a button that closes the window**,
which in the main window is `ex_esci(0)` and in a secondary one is not — there
you call the generated procedure with `EXM_CHIUDI`, which destroys the window
*and* zeroes the handles of its controls.

> **An old defect, found while writing a new one.** Adding the repaint to the
> resize turned up that *moving* had never had one: dragging a control changed
> `x` and `y` and nobody repainted the canvas, so the control was seen jumping
> to its new place only when something else caused the window to redraw. Both
> drags now end with a repaint.

### More than one window: the designer learns to count

**tested** — from the drawing to the running program: two windows drawn,
generated, compiled with real GCC inside EX-OS, and the second one opening when
a button on the first is pressed. An exide project could draw **one window
only**; now it draws eight.

**The drawing format did not change to make room.** It already had the right
shape — one line for the form, then the lines of its controls — and all it took
was letting there be more than one form:

```
F principale 400 260 prg6
c etichetta Etichetta1 1001 76 52 90 16 0 Etichetta1
F finestra2 400 260 Finestra 2
c spunta Spunta1 1003 76 124 140 20 0 Spunta1
```

The old line was called `f` and **is still read**: it had no name — it did not
need one, there was a single form — and slipping one in the middle would have
made the first word of the *title* be read as the name. So the new line got a
letter of its own. Projects made before open without noticing a thing.

**The main window keeps the names it always had**, and the others do not:
`g_form`, `finestra_crea()`, `finestra_proc()` against `g_form_opzioni`,
`opzioni_crea()`, `opzioni_proc()`. Naming them all alike would be more
symmetric, and **every project made before today would stop compiling**: its
`finestra.c` — the one the IDE never rewrites — calls `finestra_crea()` from
main. Secondary windows are opened by your code, usually from a button handler.

Three details the generator writes and a hand-writer forgets: calling
`<nome>_crea()` twice **does not open two windows** (a button gets pressed more
than once); closing a secondary window **does not quit the program**, only the
main one does; and on closing, the pointers to its controls **go back to zero**,
because `ex_distruggi` takes the children with it and those names would point
at nothing.

> **One form at a time, and not an MDI container — against what I had written
> in the to-do list myself.** The MDI had been in the toolkit since the day
> before and was the marked road; the numbers decided otherwise: the designer's
> canvas is 436x396 and a form is born 400x260. Two windows that size in there
> cover each other almost entirely — you would spend your time dragging them
> apart to see the one underneath, to gain seeing at once two things you work on
> one at a time anyway. It stays the right road the day the canvas grows, or the
> day you want to drag a control from one window into another.

### Save as, Replace, and a name that lagged behind

**tested** — inside EX-OS, with the file read back from the shell before and
after, in the same machine run. The two entries that were at the top of
exide's to-do list.

**"Save as" copies the tree, it does not regenerate the drawing.** It could
have meant two things: rebuilding `finestra.dis`, `finestra.h` and
`finestra_gen.c` inside a new directory, or copying everything and carrying
on in the copy. The first is easier to write and **throws away
`finestra.c`**, the one file of the four the IDE does not own: it is the
user's, the one where the IDE appends the missing handlers and never rewrites
anything. A "save as" that loses the bodies of the functions is not a save.
So the whole tree is copied — `src/`, `inc/`, `lib/`, `bin/`, `obj/`,
`progetto.txt`, `compila.sh` — after saving any open editors, and **the
original is left untouched**: it is a copy, not a move.

**"Replace" changes one occurrence at a time, like Find.** In source code the
same sequence of characters lives inside strings, inside comments and inside
identifiers: `msg` is also part of `message`. A "replace all" changes all
three silently, and whoever ran it finds out at compile time, or later. It is
in both editors — the source one and the file editor — and in the toolkit
`ex_area_riga_metti()` was born, which rewrites one line in the middle of the
document: sixteen lines that go through `area_tocca()`, so the colouriser's
state chain is invalidated from that row down. That is exactly why such a
primitive belongs in the toolkit: an application rewriting the row from
outside would leave the old colour behind, and only sometimes.

**And then rereading found what the happy path never touches.** Three defects,
all in the same blind spot — the paths where something goes wrong. The worst:
**copying a file onto itself deletes it, and the copy reports success**. Not a
suspicion, it is in `kernel/fs/vfs.c`: opening with `O_TRUNC` empties the file
without checking who else holds it open, so the read that follows finds zero
bytes, the loop never runs, and the function returns success. Anyone typing
the current project's path into the dialog field ended up with every file at
zero and a status line saying "project copied". The check is now in two
places, and a directory that already holds a project is not silently
overwritten. Alongside it: no return value from `mkdir` or from the copy was
ever checked — on a read-only disk exide moved to the new directory anyway,
one that did not exist. Now there is the same write test "New project" uses,
the copy counts the files that did not make it, and **if even one is missing
the IDE does not move**: half a copy plus an IDE pointing into it means the
next Save turns it into the original.

> **A defect found by the test, not by rereading the code.** `progetto.txt`
> is copied as it was, `nome = ...` line included, and the project card was
> reading the name from there: the directory was `prg6-copia` while the card
> still said `prg6` — and the window title, which derives the name from the
> directory, said the right one. Two places answering the same question
> differently; the same would have happened renaming the directory from
> outside. The cure is not to keep them in sync: it is to remove one. The name
> now **always** comes from the directory, and the file is still written, so
> the first Save puts it right by itself.

### Files and Directory: one new window, and one that did not need writing

**tested** — listing, opening, editing, saving, closing again, and checking
against the real file, inside EX-OS. The last two Strumenti menu entries that
still said "coming soon": with this round the menu is complete.

**"Files" is not the "Source" window**, and that is a choice, not a
shortcut. "Source" knows exactly three names — `finestra.c`,
`finestra_gen.c`, `finestra.h` — and half the program is written knowing they
are those three; slipping in a fourth arbitrary name would have meant
carrying that certainty everywhere. A separate window, with Save/Find/Close
and nothing else, costs less and risks nothing to what already works.

**It is scoped to `<project>/src` only**, not the whole tree: it is the only
reading of "files" compatible with "a double-click opens it as source" — a
double-click on a `.o` inside `obj/` would open nothing readable. The
colouriser is chosen from the name (`.c`/`.h` get `ex_colora_c`, everything
else none) and is **explicitly turned off on every open**: the same area
stays alive from one file to the next, and without resetting it a `.txt`
read after a `.c` would appear coloured as if it were C.

**"Directory" does not rewrite a second file manager.** exide knows how to
draw rectangles and lists; it does not know how to copy, move or delete files
safely — `filemgr` already does, with the same tree-plus-list layout this
entry has promised since the original request. Twelve lines look for
`filemgr` (first in `/exwin/bin`, then `/cdrom/exwin/bin`) and launch it with
the project directory as an argument — the same one it already accepts from
the Applications menu.

> **And search was not rewritten a second time.** The file editor wanted a
> "Find" too, identical to the one already proven in the "Source" window —
> only *which* area and *which* status line changed. `ed_cerca()` became
> `area_cerca(area, status)`, and the original stayed a one-line wrapper: two
> copies of the same loop would have been two copies to keep in step for the
> exact same algorithm.

### The project card, and a rewrite that should not have happened

**tested** — written, closed, reopened: everything came back. And a real
defect found by testing exactly that.

**It reads the same `progetto.txt` a project already writes at birth.** Not a
second format: five `key = value` lines — name, author, version, created,
description — followed by a `[nota]` marker after which everything, blank
lines included, is the note's free text.

**The name and creation date are not editable**, and that is not an
oversight: the name comes from the directory — rewriting it here would not
rename anything — and a creation date, by definition, cannot be corrected
without ceasing to be true. They are labels, not boxes. **Closing the window
saves on its own**, like the editor: it is a low-risk data card, and asking
for confirmation on low-risk information is a question people learn to
dismiss without reading.

> **"New project" pointed at an already-existing directory used to wipe the
> card.** The drawing (`finestra.dis`) was opened without truncating — a file
> already there stayed exactly what it was — but `progetto.txt` was always
> truncated: the same action treated two files of the same project two
> different ways. Found by restarting to test *reopening* a project, not just
> saving: the file on disk was already correct, checked with `cat` before the
> restart — it was the next step, not the save, overwriting it. The fix:
> check first whether the file already exists, and write only when it is
> missing.

### The compiler window: real GCC, inside EX-OS, from a drawing

**tested** — a real project, drawn in exide, compiled with GCC from the tools
CD *inside EX-OS*, linked and **launched on the desktop**.

**The compile line ends up in a file, and the file is the product.**
`compila.sh` lives in the project directory, can be read, hand-edited and run
like any other script: the «Compila» button does nothing you could not do by
typing. **Output goes to a file** (`obj/compila.log`), not a pipe — it can be
reread at leisure, which is what someone reviewing an error needs.

**A shared library links through its stub**, not an archive: in EX-OS a `.so`
is never linked, a few lines get compiled into the program that resolve names
on first call. The Libraries window picks which stubs join the command line —
`exwin` always, the rest by checkbox.

**And it waits without dying**: cc1 weighs forty megabytes, and a window
frozen for a minute looks hung. It polls whether the child is done with
`WNOHANG`, dispatches a handful of messages, sleeps an instant — the same
shape as the browser's network wait — with a five-minute ceiling past which it
stops waiting for a compiler that hanged.

> **Two defects found by running the real compiler, neither visible reading
> the code.** Options came out truncated halfway — the field is a "testo"
> control holding 63 characters, not the C buffer's 160 — and the cut
> produced an error that looked nothing like its cause: `-fno-pie` mangled
> into a lone dash, and to gcc a bare `-` means "read from stdin". The fix
> was not widening the box: it was **removing** from the box what did not
> belong there — the mandatory flags (`-ffreestanding -fno-builtin -nostdlib
> -fno-pic -fno-pie`) are now fixed in the program, not editable by accident.
> The second: the child compiled in the wrong directory — the one exide had
> started from, read-only — because `spawn_ex` inherits the parent's *cwd*
> and nothing changed it before launching.

### Three defects found by using it, and none was where it seemed

**tested** — on the browser, on exide booted from CD, and on a disk installed
from scratch.

**The menu drop-down vanished when the mouse moved.** It was not the server: it
was the drawing order. The base procedure draws the controls and *then* the
drop-down, but an application that also draws its own — the browser with the
page, exide with the form — does so **after** calling the base, and paints over
it. With the mouse still you never noticed: it is movement that delivers
`EXM_MOUSE_MOSSO` and hence a repaint. The drop-down is now drawn inside
`ex_aggiorna()`, the line with which *anyone* says "I am done drawing, show it":
whatever was drawn, the drop-down comes after.

**exide opened an empty editor.** "`mkdir` failed" does not mean "it was already
there", and the program believed it did from day one: booted from CD nothing is
writable, project creation failed at every step *silently*, and the editor opened
on a file that had never been written. The proof that counts is **writing, not
asking**: now it tries, and if it fails it says so and stops — explaining that a
read-write mounted disk is needed.

**The installer asked for the language and left the keyboard American.** The
installed system spoke Italian and typed American: letters in the right place and
punctuation not. The language table now has a column for the layout — **a
keyboard is not a language**, English is typed on a `us` and tomorrow someone
will want English on a `uk` — and `keymap` is *overwritten*, unlike every other
setting: that value was nobody's choice, it was the installation medium's, copied
a moment earlier.

> **And the best proof is a typo.** From the freshly installed disk the driver's
> commands come out crooked: `keymap -p` becomes `keymap 'p`. The tool sends
> American scancodes — if the punctuation comes out shifted, there is an Italian
> keyboard in there.

### EX-IDE: draw a window, out comes C that runs

**tested** — from the CD in QEMU with an ext2 disk mounted, and the proof that
counts is not a screenshot of the form: it is an 18 KB binary, **generated from
the drawing**, that opens inside EX-OS with the controls where I had put them
with the mouse.

```
drawing -> finestra.dis -> finestra.h + finestra_gen.c -> gcc -> ld -> runs
```

**Three panes, like Visual Basic**: the toolkit's fourteen tools on the left, the
form in the middle, the selected control's properties on the right. Double-click
a control and the editor opens **inside the function its event will call**.

**Four files, and only one is yours.**

| file | who writes it |
|---|---|
| `finestra.dis` | exide only: the drawing |
| `finestra.h` | exide only: the ids, the handles, the prototypes |
| `finestra_gen.c` | exide only: creates the controls and dispatches events |
| `finestra.c` | **you only**: exide *adds* the handlers that are missing and never rewrites what is there |

This is where VB6 broke — one file, half written by the generator and half by
hand, and every regeneration was a gamble. Here the generated and the written
never touch.

**The joint is the id, and it was already there.** `ex_crea(..., parent, ID, 0)`
gives every control a number and the event comes back as `EXM_COMANDO` carrying
it: in the drawing the button *is* `ID_PULSANTE1`, in the source there is `case
ID_PULSANTE1:`. exide is feasible here more than elsewhere because ExWin was
already shaped like VB6.

**And a toolkit defect, found because it needed it.** Lists and text areas did
not release their slot when destroyed: a window containing a list, opened and
closed four times, used up all four slots and on the fifth the list would not
open — no error, just an empty box. It had been there for months and nobody had
found it, because no program opened and closed the same window often enough. The
first one to do so was exide, on the day it was born.

> **The linker script was born empty, and the link succeeded anyway.**
> `open(f,'w').write(open(f).read()...)` truncates the file before reading it;
> `ld -T` with an empty script does not complain — it throws everything away and
> produces a 256-byte ELF with no segments. The symptom was "ELF load failed" at
> runtime, which looks nothing like its cause.

### Windows inside a window: the MDI container

**tested** — from the CD, in QEMU, with `winprova -m`: three windows in one
container, each with its own procedure, and every command on the serial line with
the **name of the procedure** that received it.

**A child window is not a server window**, and everything else follows from that.
Giving each one a real window would mean a shared memory zone apiece, a round of
requests on every open, and — above all — windows that can leave the container,
because the server does not know they should stay inside. Here a child is a
*control*: pixels inside the parent's zone, drawn by the library. The price is
stated — drag one and it stops at the edge — and that is exactly what an MDI is
for.

**Clipping, which four months of toolkit had never needed.** Drawing was clipped
against one thing only: the top-level window's pixel zone. That was enough,
because a control sits where you put it and does not move. An MDI window *moves*,
and a control larger than its client area would draw over the frame — a defect
you only see while dragging, which is to say late. Now every child is drawn
clipped twice: its frame inside the container, its contents inside its own client
area. It costs one comparison per pixel when on, and **nothing when off** — that
is, in every window that does not use MDI.

**Activate-then-act is a single gesture.** Click a button in a window that is
behind, and that button is pressed: the window comes to the front *and* the click
lands where it fell.

**Commands go to the child's procedure**, not the application's: that is what
makes MDI useful rather than decorative. And if the child has no procedure they
go to the application as always.

**Closing a child does not close the program** — the distinction lives where
whoever does not handle the close ends up, or that button would shut the whole
application down on the first click. And **Tab cycles inside the active window**:
otherwise you would watch a cursor blink in a window you are not looking at.

> **For the second time in one day the eye was wrong.** After F6 two windows
> looked active; measured, the pixels were `(30,77,125)` and `(128,128,128)` —
> active and inactive, exactly. The rule, now that it has cost twice: look at a
> screenshot to work out *where* to look, then count the pixels.

### Coloured text, and a second text area that was never born

**tested** — from the CD, in QEMU, with `winprova -c`: a piece of C chosen to
touch every role, and the colours checked by reading the **pixels** of the
screenshot rather than looking at it.

**The most important part is the part that was not written.** The obvious route
was a new control with its own cursor, its own selection, its own clipboard, its
own click-to-position: a thousand lines already written once for the text area,
and the second copy would have been a copy to keep in step forever. `areacodice`
**is not a new control: it is the same area with two different numbers** — 3000
lines of 240 columns instead of 512 of 200, plus a colouriser. The class is the
same, and past `ex_crea` there is no difference at all: same drawing, same keys,
same `ex_area_*`.

**The colouriser lives with whoever knows the language, not in the toolkit.** The
control knows how to *draw* coloured text; which words are keywords and where a
comment ends is known by whoever writes the editor. The hook receives a line and
fills in **one role per character** — keyword, type, string, number, comment,
preprocessor, function — and roles are roles, not colours: the palette is a
single table, so two editors do not colour keywords two different blues.

**And a block comment crosses lines.** The colouriser also returns *how the line
ends*, and the control keeps that state: one byte per line. It is recomputed only
from where the text changed downwards — from scratch on every repaint would be
three thousand calls for every keystroke. Type `/*` halfway through a document
and the lines below turn green as you type.

**The cursor can now be moved**, where before it could only be read:
`ex_area_vai` is what a column listing a source file's functions needs — click a
name and land on that line, at mid-height, with its context around it.

> **An hour lost reading a screenshot.** The probes said "comment" and the screen
> seemed to disagree; the defect was hunted in three places before measuring the
> PPM's pixels and finding `(0,128,0)` there — the palette's green. The lines had
> been green all along: scaled down at 800x600, a comment's green and a keyword's
> blue look alike. A screenshot is looked at; its numbers are counted.

### The toolkit learns five controls, and where new ones go

**tested** — from the CD, in QEMU, with `winprova -n`: every command lands on the
serial line with its id and value, which is a number to compare rather than an
impression.

**They were missing, and the gap was already written in the code.** Next to the
browser's settings window stood: "the toolkit has no check box, and drawing one
by hand in here would mean a control that lives in a single program". That is why
the settings switches are buttons that change their label. Now there are
**`spunta`, `radio`, `scorrimento`, `combo` and `tab`** (check box, radio,
scrollbar, drop-down and tab strip) — the first step towards `exide`, the visual
development environment.

**A scrollbar's orientation is told by its shape**, not by a style bit: wider
than tall is horizontal, taller than wide is vertical. One more bit could
disagree with the size, and then you would have to decide which of the two is
right.

**A radio's group is its siblings** — the controls with the same parent. There is
no group to declare: two sets of choices go inside two `riquadro` frames, which
is how they have always been drawn. The frame you see *is* the group that counts,
so the visual rule and the logical rule cannot disagree.

**A check box arms on press and fires on release**, like a button: sliding off
before lifting cancels. **A scrollbar acts at once instead** — an arrow held down
must scroll — and dragging its thumb wakes the application on every pixel, where
a dragged list says "I chose" only once: a dragged scrollbar *is* the document
scrolling.

**And the seven places to touch when adding another one** are written down in a
single spot, above the class numbers: the way to get this wrong is not writing a
control badly, it is forgetting one of them — and finding out because the control
draws but does not click, or clicks but Tab never reaches it.

### The window stays alive while downloading, and the mailbox has an owner

**tested** — from the CD, in QEMU: `https://www.google.com/` (200, 83 KB, 108
nodes), a local page with six images each delayed by twenty seconds, and the
host test suites (256 + 244 + 244 + 51, zero failures).

**While a page was downloading, the window was dead.** Whoever reads sleeps
inside the read, and while it sleeps the pointer does not move, the window does
not repaint and no key arrives: on a large page that is tens of seconds of a
frozen screen. The transport can now ask a question it could not ask before —
*how many bytes are there right now?* — and when the answer is zero it hands the
turn back to its host. The answer comes from the stack (`IP_MSG_TCP_STATO`,
which reserves nothing and waits for nothing) and not from a read attempt with a
short deadline: that one cannot tell a timeout from an error, and leaves a
pending reservation behind for every attempt.

**And so it can be stopped.** `Esc` interrupts the download and the previous page
stays where it was; what had already arrived is *not* kept, because a truncated
page shown as a whole one is worse than no page at all. Before this, it could not
even be offered: while downloading, no key arrived.

**The encrypted handshake says where it has got to.** Seven steps — the key, the
ServerHello, the secret, the certificates, the signature, the chain, the end —
written into the status line as they go by. And measured: the handshake costs
**490 ms** in total (the 150-certificate CA store 60 ms, DNS and the TCP
connection 320 ms). The "twenty seconds on an emulated 386" was written in three
places and had never been measured.

**The mailbox has an owner.** A graphical application receives window-server
events *and* IP stack replies in the same mailbox, and while a page downloads
there are two waiters: the one reading the network and the message loop. Each
scanned the queue looking for its own and *held* what belonged to the other, to
put it back at the end — and whoever holds something can drop it: the shelf
things were put back onto had four slots, and nobody looked at the `-1` for when
it was full. Now there is `ipc_scegli`: you pass a filter that says, of every
message, **mine / someone else's / nobody's**, and what belongs to someone else
**stays where it is**. It never passes through the hands of whoever does not
want it, so it cannot be lost.

> The shelf counts bytes, not messages, in the same six kilobytes as before. A
> mouse click is twenty bytes: it used to take one of the four slots, now
> twenty-four of them fit. And a message belonging to someone else is **skipped**
> rather than put back, which removes the trap that stalled the message pump
> every time the IP stack had a reply set aside.

**And the TCP window would not reopen.** Whoever reads in bursts — instead of
reserving and sleeping — lets the receive buffer fill up between one burst and
the next, and a fast sender fills four kilobytes in an instant. The stack
advertised the free space **only inside an ACK**, that is, only when a segment
arrived: when the buffer later drained it had no way left to say so, and the
server sat waiting for us. The symptom was an `https` page that never finished
arriving, and for a day it looked like a mailbox defect. Now whoever frees space
says so: an empty twenty-byte ACK, and the flow restarts.

### The browser runs JavaScript, and there are two engines

**tested** — 256 tests on the language, 244 on the bridge with ExJs and 244 with
QuickJS, plus fifteen panels exercised inside EX-OS (on 29 September 2026 they
are 448 on the language and 264 on the bridge with each engine).

**Two engines, one interface.** `exjs.so` is written here; `quickjs.so` is
QuickJS compiled for EX-OS. You choose which one to load, and the bridge to the
page — `exdom.so` — is the same for both: the 244 tests run identically on one
and on the other, which is how you say the interface really is one.

**The DOM a real page needs**: `document`, elements, attributes, classes,
`innerHTML`, events with `addEventListener` and `preventDefault`, forms and the
button that submits them.

**`XMLHttpRequest` and `fetch`**, synchronous and asynchronous — and the
asynchronous one is real: the request leaves, the rest of the script carries on,
and the response arrives when the message loop delivers it. The **order** in
which things happen is one of the fifteen panels, because it is the part that
goes wrong silently.

**A defect that did not look like its cause.** Two stubs in the same process can
pick two different libraries: the browser opened one engine and `exdom.so` the
other, and two engines that could not see each other were running in the same
process. The symptom was a page fault inside the first one holding a context
built by the second. Ring 3 cannot answer this by itself — there is no way to
know which pages are mapped for you without trying to read them — so the loader
answers it, with `SYS_LIB_TROVA` (0.208): the process page table *is* the list.

### Cookies, both halves of them

**tested** — 51 tests on the jar, plus the full round trip against a test server.

A cookie is not a string to send back: it is a rule about **which domain** and
**which path**, with an expiry. The jar keeps the rules, decides which cookies
apply to the address being opened, and attaches them to the request — including
requests that start inside a redirect, which is where half the web puts its
login. It is tested on its own, with no screen and no network, because matching
rules go wrong silently.

> **Persistence is not yet tested inside EX-OS**, only on the host: nothing is
> writable when booting from CD, and the full round trip needs an installed
> system.

### Sound: four cards and MIDI

**tested** — in QEMU, by listening to the file QEMU records, not to the driver's
own counters.

Four drivers — SB16, AC'97, ES1370/ES1371 and HD Audio — behind a single
protocol, so a program that plays sound does not know which card is there. MIDI
on the PCI cards is audible and in tune: it is an eight-sine wavetable, that is,
a single timbre — program change is ignored and there is no percussion. It is
declared, and it is where the work resumes.

> **What has never run is marked where it starts.** QEMU emulates the ES1370, not
> the ES1371: the sample-rate converter and the AC'97 codec inside the ES1371
> driver are written from the documented sequence and have never been executed,
> on silicon or in emulation. And **recording does not exist**: all four know
> only how to play.

### Google is not a target for the browser, and now we know why

**tested** — measured, and the road is closed.

`google.com` opens and renders. The **results** page does not, and it is not our
JavaScript's fault: with the User-Agent of Lynx, of w3m or of MSIE 6, Google
answers "update your browser", and with that of a recent Firefox it sends its
obfuscated anti-robot check. There is no third door. It is written down because
a road tried and closed is worth as much as a feature added: whoever tries it
again pays the same time twice.

### The desktop has a console of its own, shuts down, and speaks your language

**tested** — from the CD and on an ext2 disk installed from scratch, under QEMU.

**Five consoles now.** The window server used to take one of the four, leaving
whoever worked in text with three they never asked to give up. Alt+F1–F4 are now
the text consoles and graphics lives at the end: typing `exwin` switches the
screen there by itself, and returns to the starting console when graphics stops.

**And the graphics console only exists while graphics does.** Until the server
runs, Alt+F5 does nothing — there would be a black screen with a shell nobody is
watching, and no obvious way back. The state lives in the *kernel*, not in the
server, so a killed server frees the console on its own.

**`Exit` from the menu shuts down the desktop**, not just the program manager.
Applications are *asked*, not killed: each gets the same close event as the
window's close box, so anyone with unsaved work has time; then text mode returns.

**Install asks for the language** and writes it to `kernel.cfg`. The kernel never
uses it — translating is the programs' job — but it keeps it and hands it back
the way it does with `keymap`, so there are never two diverging lists.

**And it offers `hwconfig` at the end**, pointed at the freshly installed disk:
the copied `kernel.cfg` is the install medium's, and first boot from disk is the
worst possible moment to discover the disk controller's driver is missing.

**Resolution is chosen from Start > Settings** — the mechanism was already all
there (`/dev/svga.drv` writes both the `kernel.cfg` entry and a byte inside Stage
2); the window was what was missing. It applies on reboot, because the video mode
is chosen at boot through the BIOS.

**Copy and paste inside a page's form fields**, with both standards:
`Ctrl+C/X/V` and `Ctrl+Ins` / `Shift+Ins` / `Shift+Del`. The clipboard is the
whole desktop's — the same shared memory `ex_area` uses — so you can copy from a
form and paste into an editor.

### The browser holds a real page: layout, images, characters, forms

**tested** — from the CD, under QEMU, on Wikipedia's "Operating system" article
(676 KB) and on pages built for the purpose.

**The slowness was no longer the network, it was layout.** Every image that
arrived re-laid-out the whole document. When the `<img>` declares `width` and
`height` the final size is known before a single byte is downloaded: the space
is reserved right away, and the image drops into it without moving anything.
From 7.0 s to 3.3 s for twelve images — and the proof that the text does not
move is pixel by pixel: **zero** pixels changed outside the image band.

**The arena was not full of text: it was full of attributes.** Measured on that
article: node text 71 KB (15%), tag names 20 KB (4%), attributes 386 KB (81%).
A page with 70 KB of words was being truncated because there was no room for
the attributes. Raised to 1 MB — and `ATTR_MAX` to 16000, since that article
has ~13,600 attributes — the page **is no longer truncated**.

**How many images to keep is decided by the machine**, not by a constant: one
sixteenth of the free memory, read with `meminfo()`. A fixed ceiling was stingy
on a large PC and caused `OUT OF MEMORY` on a 32 MB one. And the room is
checked *before* downloading, so an image that will not fit costs neither
network nor CPU.

**`font-family` is now read.** Before, every page came out in serif and
monospace only ever arrived from the `<pre>` tag. The list is scanned and the
first recognised name wins — real names count as much as the generic ones,
because half the web just writes `font-family: Courier New`.

**The characters that were missing.** Liberation covers 2327 codepoints, DejaVu
5918: the fallback is **per character** onto DejaVu rather than replacing the
font, so the text stays as it is and only the holes are filled. Greek,
Cyrillic, Hebrew and Arabic render. And numeric entities above Latin-1 —
`&#8212;`, curly quotes, ellipses — are no longer `?`.

**`colspan` and `rowspan`**, without which any table with a heading spanning
two columns pushed every cell after it out of place.

**And forms were not receiving keystrokes.** The cursor was not what was
missing: the *keys* were. Focus stayed on the address bar — a toolkit control —
while a page's fields are drawn rectangles, which cannot hold focus. You typed
into the address bar believing you were typing into the form. The cursor now
moves with arrows, Home, End and deletions, and inserts mid-text.

> **A toolkit defect, not a browser one:** when a text box consumed a key,
> `exwin` repainted the background and the controls *without telling the
> application*, so as not to wake it for every letter. Right for a window made
> only of controls; for one that also draws its own content, that content
> vanished on every keystroke. It affects any program mixing controls with its
> own drawing.

### Real users: two accounts, `sudo`, and a recovery when login is broken

**tested** — install from scratch on ext2, both accounts asked for and created,
then boot from the disk: `uid=1000(graziano)`, home `/home/graziano` owned by
them. `sudo id` returns `uid=0(root)`, and after `exit` from `sudo -s` you are
back to `uid=1000`.

Accounts used to be created by `login` on first boot, and it created **one**:
root. From there on you always worked as the administrator, which is how any
mistake becomes any amount of damage. Now the installer asks for two — root to
repair, yours to work — and also asks whether yours should be able to do root
things with its own password.

| | |
|---|---|
| `/boot/utenti` | `name:uid:gid`, 0644 |
| `/boot/ombra` | `name:salt:digest`, 0600 — SHA-256 of `salt:password` |
| `/boot/amministratori` | one name per line, 0644 |
| `lib/exuser` | read a password without echo, verify it, add an account |
| `bin/sudo` | the command |
| `SYS_SU` (254) | the narrow capability: «become root IF you know the password» |

    sudo <command> [arguments]   runs that command as root
    sudo -s                      opens a root shell
    sudo                         does nothing and prints the usage

! **RUNNING A COMMAND AND OPENING A SHELL ARE NOT THE SAME THING SAID TWO
WAYS.** With `sudo command` the powers last as long as the command and end by
themselves; with a shell they last until somebody remembers to leave. The
second one is available — `-s` — but it has to be **asked for**: opening it for
someone who typed `sudo` and Enter would mean handing the more dangerous of the
two to somebody who did not ask.

! **THE `sudo` PROGRAM HAS NO POWER OF ITS OWN**, and that is what holds up
everything else. It is not setuid — the setuid bit on files does not exist in
EX-OS, on purpose, because it would make every executable carrying it dangerous
and there is no way to audit them all — and it decides nothing. It reads a
password, hands it to the kernel, and **the kernel decides**. A `sudo` replaced
with some other program is just some other program.

! **THE CHECK IS IN THE KERNEL BECAUSE IT COULD NOT BE ANYWHERE ELSE.**
`/boot/ombra` is 0600 root and must stay that way: if it were readable, anyone
could carry the digests off and try them at leisure on another machine. So the
comparison has to be done by somebody who can open that file. It is the same
reason `su` is setuid root on Unix, and it costs an SHA-256 inside the kernel.

! **AND THE KERNEL COULD NOT OPEN IT.** `SYS_SU` runs in the caller's process,
uid 1000, and the VFS was looking at the **process's** credentials instead of
those of whoever was really reading. The fix is `vfs_open_autorita()`: not a
bit inside `flags` — that would come from `sys_open`, that is from a number the
user chooses, and guessing it would be enough to read the passwords — and not a
global state either, which would hold for **every** process while it is on,
while the VFS reschedules in here. The permission travels as an argument and
ends with the call.

! **AND A CONSOLE THAT CANNOT OPEN `login` IS NOT PROTECTING ANYTHING**: it is
a console whose authentication is **corrupt**. Leaving it shut does not defend
— whoever is standing at the machine boots from CD and mounts the disk in
thirty seconds — and it removes the only way to repair it from the inside. A
root shell opens, and says so plainly before it does: «this shell runs as root
and NOBODY has logged in». It is not a login: it is a broken machine opening up
to be repaired.

### `ls -l`: permissions and owners are visible

**tested** — and it found two defects, one of them in the kernel.

! **ONE MORE CALL, NOT ONE MORE FIELD IN `Stat`.** Changing a structure that
programs already pass around means rebuilding everything that uses it, and
`Stat` is used by anyone who opens a file. `st_uid` and `st_gid` stay zero and
keep saying so; the truth is asked for by whoever wants it, with `statperm()`
(`SYS_STATPERM`, 253).

! **THE DATA WAS ALREADY THERE AND WAS NOT COMING OUT**: `VfsStat` has carried
mode, uid and gid ever since ext2 learned about owners, but `sys_stat` was not
copying them. What was missing was the transport, not the information.

! **AND `VfsStat` WAS NOT INITIALISED.** On a CD, `ls -l` showed different
permissions for every file and five-digit owners: `stat_interno()` left mode,
uid and gid at whatever was on the stack — only the ext2 branch wrote them,
while ISO 9660, the floppy's FAT12 and the root did not touch them at all. And
it was not cosmetic: **`vfs_permesso()` decides on `st->modo`**, where zero
means «this volume has no owners, let it through».

On a volume without owners `ls -l` prints `?????????` and `-`, which is the
truth: on FAT and on ISO 9660 the owner does not exist.

### The screen is recomposed only where it changed

**tested** — measured with a temporary probe in the compositor loop, not
estimated:

    recompositions while moving the pointer
        29 of   260 pixels
        17 of   240
         2 of   117
        39 of 480,000   (startup, new windows, button presses)

that is, **260 pixels instead of 480,000** — roughly 1850 times less — for the
case that repeats with every movement of the hand.

! **THE CLIPPING LIVES IN THE TWO PRIMITIVES, NOT IN THE CALLERS.** `px()` and
`riempi()` are the only two roads to the framebuffer, so everything that draws
— frames, grips, outlines, the pointer — inherits the clipping without knowing
it exists. Putting it in the callers would mean remembering it in every new
function, and sooner or later somebody does not.

! **THE CLIENT-AREA COPY IS THE EXCEPTION**, and it has to be: it deliberately
does not go through the primitives, because it works whole rows at a time with
MMX and that is what makes it fast. There the clipping is applied by hand.

! **THE DEFAULT IS «EVERYTHING», AND IT MUST STAY THAT WAY.** A dirty region
that is wrong on the small side leaves old pixels on the screen: a defect that
does not show where it was made and that turns up as «every so often a piece of
a window stays behind». Today **one case** is narrowed, the pointer's movement;
the other eleven still declare the whole screen, and that is stated.

### The browser: tables, lists, `<pre>` and style sheets all the way

**tested** — right-hand edges identical on every row (232, 469, 753), gaps of
8 px, sum 744 = the width of the area.

! **A COLUMN'S WIDTH IS NOT KNOWN UNTIL EVERY CELL IN THAT COLUMN HAS BEEN
LOOKED AT**, and it is the only place in the browser that wants **two** passes:
the rest of the page lays out forwards, one word after another, without going
back.

! **AND WHILE MEASURING YOU DO NOT ALIGN.** That is the defect the pixels
found: the default sheet centres `<th>`, so the measuring pass pushed the
pieces into the middle of the row and the width came back as «half the page»
instead of «as wide as the word». Alignment decides **where** to put a row,
measuring asks **how much** it takes. No `colspan`/`rowspan`, no borders:
stated.

`<hr>` used to be just some air: now it is a line, drawn as a background two
pixels tall because that is exactly what it is. `<ul>` and `<ol>` have their
marker, and for `<ol>` the number is counted **among siblings** — two nested
lists would hand each other their numbers.

! **INSIDE `<pre>`, SPACES AND NEWLINES ARE THE CONTENT**, and that is the
whole reason the tag exists. The fix belonged in `exhtml.so`, not in the
browser: the parser collapses any run of whitespace to a single space — which
is the HTML rule and is right for everything else — and collapsing it there
means no user of the library, however careful, can ever put it back. The
information is lost before it reaches them.

From the style sheets, **alignment, the four margins and the background
colour** are now applied as well; `excss.so` was computing them and the browser
was throwing them away — three properties out of the eight the library promises,
discarded by its user, the kind of gap that raises no error at all.

! **ALIGNMENT CANNOT BE APPLIED WHILE WRITING**: to centre something you need
to know how wide the row is, and you only know that when it is finished. The
first piece is marked, and at the line break every piece on that row is moved.

! **A BACKGROUND IS NOT A PIECE, IT IS WHAT LIES UNDER THE PIECES.** It lives
in a list of its own and is drawn before all the text: putting it among the
pieces would mean painting over words already written, because the order of the
pieces is the document's and has nothing to do with depth.

### «About», and the clock that was not disappearing

**tested** — and the first diagnosis was wrong, disproved by an A/B.

Every desktop program — browser, file manager, editor — now states its name,
what it does, the author, and **the memory it is using**: image
(`_start`→`_bss_end`), heap (`sbrk(0)`) and stack. From the shell, `ver` says
it. It lives in `lib/exinfo`, because four copies of the same box diverge at
the first line added.

! **THE CLOCK WAS NOT DISAPPEARING ON THE FIRST CLICK: IT WAS GOING UNDER.** I
had blamed the window repaint on any unhandled message, and the A/B disproved
it — two runs identical to the pixel, the only difference being the digit of
the clock. The real cause was `in_cima()`, which re-raised a window that was
already on top: the bar is `WIN_ST_SOPRA`, and re-raising it put it **below**
the others in the same layer.

### A browser: from the network to the screen

**tested** — `http://www.google.com` returns 200 and 82550 bytes;
`http://example.com` renders laid out in `/exwin/bin/browser`, with the heading
in Liberation Sans Bold at 22 and the body in Serif at 15. And the **page's
images show up**: a run against three hand-generated PNGs gives exactly 3000
pixels for each of the three expected colours — that is, both the natural size
and the one declared with `width`/`height` are right to the pixel.

| | |
|---|---|
| `lib/exhttp/http.c` | HTTP/1.1 without the network: URL, request, headers, chunked body |
| `lib/exhttp/exhttp.c` | the TCP transport, redirects |
| `lib/exhtml/html.c` | from text to tree — **`/exwin/lib/exhtml.so`**, available to any program |
| `bin/scarica` | fetches a page and prints or saves it |
| `exwin/bin/browser` | address bar, links, scrolling, images |
| `lib/eximg/eximg.c` | PNG, JPG and ICO — opened on demand, not linked in |

! **THE TRANSPORT IS A PARAMETER, NOT SOMETHING KNOWN.** Today TCP sits under
HTTP; tomorrow, for `https://`, TLS will. If this code opened the connection
itself, that day it would have to be rewritten — and it would be the second
time «read the headers, then the body» gets written.

! **`chunked` IS NOT OPTIONAL.** A server that does not know in advance how long
the answer will be — that is, any page generated on the fly — does not send
`Content-Length`: it sends chunks. Without unrolling them you would see the
hexadecimal length numbers in the middle of the text.

! **HTML IS NOT XML**, and that is the whole difficulty: tags stay open, close in
the wrong order, half of them are missing. `<ul><li>one<li>two` are two
siblings and not a staircase; `<b><i>x</b>` closes up to the `<b>`; inside
`<script>` and `<style>` there **is no markup**, or from the JavaScript's first
`a < b` onwards the tree is garbage.

! **`https://` WORKS, AND ACTUALLY VERIFIES.** TLS 1.3 written here: X25519 for
the key exchange, ChaCha20-Poly1305 for the data, the certificate chain checked
against a store of real CAs and the site name matched against the
`subjectAltName`. Signatures are verified in RSA-PSS **and in ECDSA over P-256
and P-384**, which is what it takes to open real sites: wikipedia.org,
news.ycombinator.com and github.com only have elliptic certificates. Without a
CA store nothing opens: encrypting with whoever answers means encrypting with
whoever is in the middle, and the bar would say `https://` all the same.

! **FORMS ARE DRAWN, FILLED IN AND SUBMITTED**: text and password boxes, check
boxes, selects with a drop-down list, buttons and text areas are drawn like the
system's own controls, take keystrokes, and the button really submits — **over
GET and POST**, percent-encoded.

! **AND THE CONNECTION IS REUSED.** Over `https` the handshake is the whole
cost — ephemeral key, certificate chain, signature — and a page with ten images
paid it ten times. Now the connection is kept when the end of the body is
known, the server's `Connection: close` is honoured, and a request is retried
once if the other side closed without saying so.

! **AND COLOURS WRITTEN IN ATTRIBUTES COUNT**: `bgcolor`, `text`, `align`. Half
the web still uses them — Hacker News's orange bar is a `bgcolor` on a
`<table>` — and they sit at the lowest step of the cascade, below every style
rule.

! **AND IMAGES COME IN THREE FORMATS**: PNG, JPEG and GIF (first frame,
transparency included).

! **IMAGES COME AFTER THE TEXT.** The page is laid out and drawn with the words
alone; only then is one image fetched at a time, and on each arrival the page is
laid out again. Fetching them first would mean an empty window until the last
one answers, and one that does not answer costs eight seconds by itself. One
that never arrives leaves its place to its `alt`, which is what that attribute
is for.

! **AND THE PIXELS BELONG TO THE BROWSER, NOT TO THE DECODER**: it decodes,
copies into the size it will be drawn at, and gives the natural bitmap straight
back. Keeping it would mean letting the page choose how much memory to take —
128 KB of PNG can be 4000×3000 pixels, that is 48 MB on a machine that has 32.
The ceilings are declared: twelve images, 128 KB per file, 512 K pixels in all.

! **STYLE SHEETS ARE THERE, in `/exwin/lib/excss.so`**: `<style>`, `<link
rel=stylesheet>` and the `style=` attribute, with the real cascade (origin,
specificity, order). Selectors by type, class, id, descendant and list; colors,
sizes, bold, italic, `display:none`, alignment and margins.

! **AND WHAT CANNOT BE READ IS DISCARDED, NOT GUESSED**: `div > p` does not
become `div p`, a selector longer than the ceiling is dropped rather than
shortened — shortening it would make it **wider** than the original — and `2em`
is refused rather than taken for two pixels. Less style, never wrong style.

! **AND THE APPEARANCE TAGS BECAME RULES**: `h1`, `<b>`, `<i>`, `<strong>`,
`<em>` and the link color now live in a built-in sheet at the lowest cascade
origin, so a page can override them. They used to be `if`s in the engine, and
`<b>` and `<i>` were not there at all.

What is **not** there, declared: JavaScript, `@media`, relative units,
`colspan`/`rowspan`.


### Fonts: TrueType, measured against FreeType

**tested** — six Liberation faces at six sizes inside EX-OS, and the rasterizer
compared pixel by pixel with FreeType over 1460 glyphs: **bounding box
identical 1460 out of 1460**, mean difference 0.94 levels out of 255.

| | |
|---|---|
| `lib/exfont/exfont.c` | the EXFN bitmap format, inside `exwin.so` |
| `lib/exfont/ttf.c` | the TrueType container |
| `lib/exfont/raster.c` | outlines → coverage, in 26.6 integers |
| `exfont.so` | instance, glyph cache, opened on demand |

! **`strlen(s) * 8` IS THE SUM TO REMOVE BEFORE SOMEONE WRITES ANOTHER ONE ON
TOP OF IT.** It is true only with the system font: a layout engine born on that
assumption would have to be rewritten the day a proportional font arrives. That
is why fonts came **before** the browser.

! **THE ARITHMETIC IS INTEGER.** On the declared Pentium 133 floating point is
slower, but above all every process that touches the FPU pays a state save at
every switch — and drawing text is what one does continuously.

! **THERE IS NO 64-BIT DIVISION** in an EX-OS library: it links without libgcc,
so `__divdi3` is not there and the link fails.

! **THE COMPARISON WITH FreeType FOUND A DEFECT NO HYPOTHESIS WOULD HAVE
FOUND.** On the first pass identical boxes were 95.4%, and the missing ones had
a shape: at 16 pixels almost every capital came out one pixel shorter. The scale
truncated instead of rounding — half a sixty-fourth lost that becomes a whole
pixel.

What is missing, declared: hinting (which is why the interface still uses the
8x16), kerning, ligatures, basic plane only, CFF refused on purpose.


### `rename` replaces the destination, like POSIX

**tested** on ext2, FAT12 and FAT16.

Up to 0.184 `rename()` returned `EEXIST` if the destination existed. It was a
declared choice, and it did not hold:

! **«DELETE FIRST» IS NOT EQUIVALENT.** There is only one scheme for saving a
file without risking losing it: write alongside, then **swap**. If the swap does
not replace, you have to delete first — and between the deletion and the swap
**the file does not exist**.

! **AND THAT WINDOW CAN ONLY BE CLOSED IN THE KERNEL.** `vfs_rename` holds the
filesystem lock for the whole operation: no other process sees the intermediate
state. In user space that guarantee cannot be had.

! **THE REPLACEMENT LIVES IN THE VFS, BEFORE THE DISPATCH**, so it holds for
ext2, FAT12 and FAT16/32 without any driver reimplementing it. POSIX rules on
types: a directory only over an empty directory, a file only over a file. And
`rename("x","x")` does nothing — without that check the replacement would
**destroy x**.


### The taskbar: the clock, and applications that add themselves

**tested** — the clock advances on its own (06:52 → 06:53 in 75 seconds); the
«Applicazioni...» menu adds, removes and saves on ext2.

! **THREADS DO NOT EXIST IN EX-OS**, and the clock is a separate **process**.
And even if they existed, here a process is better: a thread inside the program
manager would share its message queue, so a busy program manager would be a
stopped clock.

! **`ex_sveglia()` AND `EXM_TEMPO`**: without them an application cannot do
anything by itself — the message loop sleeps until an event arrives. It costs no
extra round: the `poll` already has a 200 ms deadline.

! **AUTOSTART IS A DIRECTIVE, NOT A MARK ON THE ENTRY.** One may want a program
that starts on its own and does **not** appear in the menu — a panel, a clock —
or an entry that does not start by itself.

! **`ipc_rimetti()`**: the mailbox is one and the consumers are more than one.
Whoever waits for an answer from the IP stack scans the messages and used to
**throw away** the others — in a browser those are the user's clicks. Now they
are put back, and **at the end**: the shelf is served before the kernel queue,
so putting one back and re-reading immediately would return the same message
forever.


### The graphical interface: a window server in ring 3

| | |
|---|---|
| `/exwin/bin/wserver` composes windows and moves the pointer, **in ring 3 and unprivileged** | tested |
| **ExWin** toolkit, Win32-style, with headers for **C, C++ and FreeBASIC** | tested |
| Controls: window, button, label, text box, group box, separator, header, terminal | tested |
| `exwin` brings up graphics **on console 5**: Alt+F5 goes there, Alt+F1 comes back to the shell | tested |
| A **shell inside a window**, over two pipes | tested |
| Image backgrounds: BMP today, and the reader table is already the right shape for JPG, PNG and ICO | tested |

! **IT RUNS IN RING 3, AND THAT IS THE POINT.** When the server dies, only it
dies: kernel, scheduler, serial console and keyboard stay alive, and the screen
is restored with `/bin/testo` — which you type blind, and which was built as
the safety net *before* the server was written.

! **IT DOES NOT DRAW WINDOW CONTENTS, IT COMPOSES THEM.** Every window is a
shared memory zone the client fills with pixels; the server adds the border and
the title bar, stacks them and copies them to the framebuffer. A client that
draws badly ruins its own window, not the screen. It is also why image decoders
live in the client library: a JPG reader inside the server would be a defect of
**every** application at once.

! **CLIENTS ALWAYS DRAW IN 32-BIT ARGB** and know nothing about the screen. The
conversion to 16, 24 or 32 bits lives in exactly one place. A toolkit that had
to know the screen format would have six paths to try instead of one.

### The desktop: `/exwin`, taskbar and start menu

| | |
|---|---|
| `pm` — desktop, taskbar at the bottom, **Start** button, menu of applications; the right button creates, renames, copies and deletes | tested |
| **Exit** (back to the shell) and **Shut down** entries in the menu | tested |
| `/exwin/bin`, `/exwin/lib`, `/exwin/dev` — graphical applications **do not live in `/bin`** | tested |
| The application list is a **text file**, `/exwin/lib/applicazioni.txt` | tested |
| `filemgr` — file manager: scrolling list, directories first, right button, drag and drop, opens every file with its program | tested |
| `edit` — text editor: several files in tabs, find and replace, undo, clipboard, Ctrl+S, Ctrl+Q | tested |

! **GRAPHICAL APPLICATIONS DO NOT LIVE IN `/bin`, AND THAT IS A DECISION.**
Programs in `/bin` are launched from a shell and talk to a terminal; these want
the window server, and launched without it they do nothing. Mixing them would
mean an `ls /bin` where half the names cannot be used where you are looking.
Same reason drivers live in `/dev`.

! **THE LIST IS A FILE, NOT A COMPILED TABLE.** Adding an application is one
line. A list inside the binary would mean rebuilding the program manager for
every new application, and **whoever installs a program does not have the
sources**.

! **A FILE LARGER THAN THE LIMITS IS LOADED IN PART AND SAVING IS BLOCKED.**
Saving what was read would mean erasing the rest of the file without ever
having shown it: it is the quietest way an editor has of destroying data. The
limit — 512 lines, 200 columns — follows from the bump allocator, where
`free()` gives nothing back.

### Shared libraries: `exwin.so`, `exdlg.so`, `libc.so`

> **History.** This is how libraries worked until kernel 0.350. Since 0.351 the libc is
> `/lib/ld-exos.so` and the EX-OS libraries are ELF shared objects: see
> [Writing a shared library](sviluppo.md#writing-a-shared-library). `SYS_LIB_APRI`, `libc.so`, the bridges
> and the fixed addresses below are gone.

| | |
|---|---|
| `SYS_LIB_APRI` (248): the kernel maps a library **once** and attaches it to whoever asks | tested |
| `.text`/`.rodata` **shared** across processes; `.data`/`.bss` a private copy | tested |
| Resolution **by name**, not by position: update the library without recompiling applications | tested |
| `/lib/libc.so` — **322 functions**, used by 39 programs | tested |
| `/exwin/lib/exwin.so` — the toolkit; `/exwin/lib/exdlg.so` — the Open/Save dialogs | tested |
| Headers do not change by a single line, and neither does application source | tested |

```
    0x04000000   exwin.so    the toolkit
    0x04400000   exdlg.so    the dialogs
    0x04800000   libc.so     the C library
    0x08000000   programs
```

What it saved, measured:

| | before | after |
|---|---|---|
| all of `/bin` | 850,132 | **608,468** |
| EX-OS ISO | 4728 KB | **4252 KB** |
| `libctest` (text) | 64,861 | **33,312** |
| graphical applications | ~37,000 | **~15,000** |

! **THIS IS NOT REAL DYNAMIC LINKING, AND THAT IS DELIBERATE.** A `.so` with
`ld.so`, PIC code, GOT and PLT is the standard road, and it is months of work:
the ELF loader rewritten, a dynamic linker written, the libc rebuilt as PIC.
And any defect in there would be a defect of **every** application at once.

Here a library is a perfectly ordinary ELF — `ET_EXEC`, not PIC — linked at a
**reserved** address: it is always there, so there is nothing to relocate and
no GOT is needed. What was actually wanted — updating the library without
recompiling applications — comes from resolution by name.

! **THE ORDER OF THE TABLE IS NOT PART OF THE ABI.** With a positional table,
reordering entries would break every already-compiled application and no error
would say so: you would simply call the wrong function. With names you can add,
reorder and rewrite the body of any function. Only **removing** a name breaks
things — which is exactly the bargain a DLL makes.

! **FUNCTIONS ARE FORWARDED WITHOUT KNOWING THEIR SIGNATURES.** There are 322
of them: writing the thunks in C would mean copying 322 signatures, each one
silently wrong-able. A thunk in assembly is an indirect `jmp` that touches
neither the arguments nor the return value — `printf: ff 25 c4 25 00 08
jmp *0x80025c4`. It is the same job a PLT does, and `tools/genlibc.py`
generates them by reading the real symbols with `nm`.

! **THE FIVE GLOBAL VARIABLES CANNOT BE.** `errno`, `stdin`, `stdout`,
`stderr`, `environ`: a program writing `errno = 0` would write into its **own**
copy while the libc reads its own — two variables with the same name, and no
error anywhere. The address is exported and the header turns the name into a
read of it: `#define errno (*__errno_dove())`. Source using them does not
change.

! **AND STARTUP CANNOT BE SHARED.** `_libc_start` touches `main`,
`__init_array_*` and `__fini_array_*`, which belong to the binary they sit in.
Inside the library `main` would not even exist, and the arrays would be the
library's — empty: the program's global constructors would never run, **and
nobody would say so**.

! **`login` AND `install` STAY STATIC**, and that is a decision: they are the
two programs you get in with and repair with. If `libc.so` were missing or
broken, a login linked against it would make the system unreachable with no way
to fix it from inside.

### Installing by components

| | |
|---|---|
| `install` shows the components found on the medium and asks about them **one by one** | tested |
| `install -m` minimal system, `install -t` everything: no questions | tested |
| `copia_albero()` follows subdirectories: a component is not one level deep | tested |

! **THE MINIMAL SYSTEM IS A CLOSED LIST; EVERYTHING ELSE IS OPTIONAL.** `bin`,
`boot`, `lib`, `dev`, `drivers` are what EX-OS cannot start without. Any
**other** directory in the root of the medium is a component, and the installer
finds it by itself.

It is the opposite of a list written inside the installer: adding a package —
`/exwin` today, whatever comes tomorrow — means **putting its directory on the
medium, and nothing else**. Whoever prepares a package does not have the
installer's sources.

! **THE CHOICE IS MADE BEFORE ANYTHING IS WRITTEN.** Asking "shall I install
/exwin too?" after the kernel has already been replaced would mean that
answering "cancel" no longer cancels anything.

### Four old defects, and what they have in common

| | |
|---|---|
| Keyboard focus was not focus: the taskbar took every key | fixed |
| The shell had lost redirections and environment for three days, silently | fixed |
| `wserver.drv` did not know `-i`: the probe **started** it and installing from CD hung | fixed |
| `cat` with no arguments did not read `stdin`, so in a pipe it was useless | fixed |

! **FOCUS WAS NOT FOCUS.** The server sent the key to the last window drawn.
True while draw order depended only on who had come to the front; false since
`WIN_ST_SOPRA` exists, which keeps the taskbar permanently on top. From that
day **no window could receive a key** while the program manager was running.
The defect was neither in the editor that seemed deaf nor in `WIN_ST_SOPRA`: it
was in a function that decided **two** things while its name promised one.

! **A MAGIC NUMBER PROTECTS AGAINST DAMAGE, NOT AGAINST DRIFT.** Of
`SpawnExtra` — the structure that crosses the `spawn` syscall — there were
**four copies**. Three were updated, the fourth (the shell's) was not. The
kernel did exactly what the magic exists for: it did not recognise the block
and **ignored** it rather than reading it crooked. But "ignored" meant that for
three days `hello > file` printed to the screen and left the file at zero
bytes, **with no message**. Silence is not noticed.

The fix is not to update the fourth copy: it is to **not have four**.
`lib/include/spawn_abi.h` is the single definition, and at the bottom it has
`typedef char spawn_abi_misura_invariata[(sizeof(SpawnExtra) == 596) ? 1 : -1];`
— a field added without changing the magic now stops the **build**.

! **AND SIX TIMES "AN OUTPUT THAT DOES NOT KNOW IT IS STALE".** Fake
prerequisites on the floppy target, `uhci.drv` missing from the ISO's, the SVGA
resolution not a prerequisite of Stage 2, the images not depending on the
`Makefile`, and twice a `Makefile` variable used as a prerequisite **before**
being defined — where `make` expands it to the empty string. The second one
made 294 tests appear to run against the shared libc while they ran against the
static one. **A prerequisite written with an empty variable is not a weak
prerequisite: it does not exist, and nobody says so.**

### Drivers: the machine picks them, they are not copied wholesale

| | |
|---|---|
| A `-i` convention shared by every driver: probe, report, exit 0 if needed here | tested |
| `-i` **does not touch the device**: it only reads from the PCI bus | tested |
| A `/drivers` catalogue on the EX-OS CD, separate from the `/dev` that boots it | tested |
| `hwconfig -d <mount>`: probes the catalogue, installs into `<mount>/dev` only what answers | tested |
| `install` calls that selection instead of dumping `/dev` onto the disk | tested |
| Cross-check on NE2000 and on AMD PCnet: each installs only its own driver | tested |

An installed disk ends up with the drivers that work on **that** machine.
Before, everything on the CD went across: the driver for the network card the
machine does not have, and `floppy.drv` — an ET_DYN module that `spawn()`
rejects, that is, a file nobody could load, installed on every installation.

There is no list of drivers anywhere, and that is deliberate: a list would be a
second truth alongside the contents of the directory, and the two diverge the
first time a driver is added or removed. The question goes to the driver, which
is the only one able to answer it.

! The easiest thing to get wrong here, and what the first version did get
wrong: `-i` runs on a **running** system, where the autoexec has already
started the right driver. Initialising the card in order to probe it reset it
underneath whoever was driving it, and resetting a busy card answers with an
unexpected status — so a driver declared itself unnecessary on the very machine
whose card it was driving at that moment. Hence the rule: look, do not touch.

### A bigger shell: VESA graphics mode and `svga.drv`

| | |
|---|---|
| 640×480 → **80×30**, 800×600 → **100×37**, 1024×768 → **128×48** characters | tested |
| `/dev/svga.drv <mode>` picks the resolution, the way `keymap` picks the layout | tested |
| It is a driver in full: `hwconfig -d` installs it onto the disk by itself | tested |
| It says **loudly** that a reboot is needed: Stage 2 sets the mode | tested |
| Default: 80×25 text console, system identical to before | tested |
| Any VBE probe failure falls back to text, never to a black screen | tested |
| The kernel reports it when `kernel.cfg` and the bootloader disagree | tested |

! **It is not a driver, and it cannot be one.** Setting a VESA mode means
INT 10h — that is, the BIOS, that is, **real mode**. By the time the kernel is
running that door is already shut, and in ring3 it never was open. The only
one who can do it is **Stage 2**, before the switch to protected mode, and
that is where the VBE probe lives: `bootloader/stage2/loader.asm`.

The kernel receives address, pitch, dimensions and depth in `BootInfo` and
draws the console into the framebuffer with the 8×16 font in
`kernel/arch/x86/font8x16.c`. The rest of `vga.c` never noticed: the whole
console — scrolling, ANSI parser, four virtual consoles, erasures — works on
its own cell array, and it is `riversa_cella()`, `riversa_tutto()` and the
cursor that know where those cells actually end up.

**How the choice reaches the bootloader.** Stage 2 has no filesystem: Stage 1
hands it a ready-made sector map for the kernel, and on a hard disk not even
that. It cannot read `kernel.cfg`. So `svga.drv` writes in two places — the entry
in `kernel.cfg`, which is the configuration, and a byte marked by the
`SVGAMODE` signature inside the Stage 2 image, which the bootloader reads from
itself. They are not two truths: only `svga.drv` writes the second, and the kernel
**compares them on every boot** and says so if they diverge. It is the same
bargain as the sector map `install` writes into the boot sector.

Three real defects met while building it, all three silent:

- **Stage 2 did not fit.** The limit was 1280 bytes — the GDT sat at `0x0A00` —
  and it already used 1095. The GDT moved to `0xE400`: only that file knows
  it, writes it and loads it, and moving it was the remedy the size-limit
  comment already pointed at.
- **Page fault at `0xfd00c000`.** The framebuffer was mapped only in the
  kernel page directory, but the console writes while a process is running
  too, and at that moment `CR3` is that process's.
- **`PMM: page out of range` on every process that exited.**
  `paging_destroy_directory` treated the framebuffer entries as user pages and
  returned them to the PMM — which are not RAM. Worse: it freed the shared
  page table, so the first process to die would have left every other one
  without a screen.

And one of performance: the first version redrew 3700 cells on every scroll —
half a million writes into video memory, which does not go through the cache —
and the system reached the prompt in tens of seconds. Now it scrolls the
framebuffer with a single copy and repaints only the last row.

**Three defects closed while testing it on an installed disk**, which is where
`svga.drv` is actually of use — from the CD you cannot write anyway:

- `svga.drv` looked for `/boot/stage2`, but `install` writes **`/boot/stage2.bin`**:
  it answered "Stage 2 image not found" on exactly the machine where it was
  meant to work.
- The backup was called `kernel.cfg.bak` — two dots, not a valid 8.3 name —
  so on FAT it failed with an error about names while the user was changing
  the resolution. It now replaces the extension: `kernel.bak`.
- `hwconfig` recognised drivers by comparing `.drv` **case-sensitively**: on
  ISO 9660 with Joliet the names are lowercase, on FAT they are `KBD.DRV`.
  Every earlier test had been on the CD, so it never showed.

And a regression introduced by the driver probe itself: **installing from the
floppy no longer installed any driver at all**, `kbd.drv` included, because
without a CD there is no catalogue — and the installed system fell back to the
in-kernel IRQ1 handler with nothing to explain it. Now `/dev` of the running
medium is the last entry of the catalogue: it is a legitimate catalogue, and
its drivers get probed like all the others.

### Two images, and nothing is left out

| | |
|---|---|
| `make iso-tutte`: builds `dist/exos.iso` and `dist/exos-tools.iso` | tested |
| Every program declares its destination in `PROGRAMMI_FLOPPY` or `PROGRAMMI_CD` | tested |
| `make verifica-programmi`: stops if a source under `bin/` or `drivers/` is left out | tested |
| The `i386-exos` cross is put on PATH by the Makefile, not by whoever runs `make` | tested |
| `bin/xcp` and `pcnet.drv`, which had been left out, are now in | tested |

The two images answer two different questions:

- **`dist/exos.iso`** — the **system**: kernel, base commands, networking
  (`ping`, `ftp`, `telnet`, `dhcp`, `host`, `netdetect`…) and every driver. It
  is bootable, and it is a **superset of the floppy**, not a different thing.
- **`dist/exos-tools.iso`** — the **languages**: `gcc`, `g++`, `cpp`, `cc1`,
  `fbc`, `as`, `ld`, `nasm`, `ndisasm`, `make`, libstdc++, OpenSSL. 150 MB
  installed separately with `toolinst`.
- **`dist/floppy.img`** — the **base system** only: boot, prepare a disk,
  install itself, read and write files. What fits in 1.44 MB.

! **A source that is in no list is not compiled and lands on no image, and
nobody notices.** That happened for months with `bin/xcp/`: the source was
there, the rule was not, and the command simply did not exist on the machine.
`pcnet.drv` had the opposite problem, equally silent — a rule existed, but no
list named it: it got built only as a side effect, because the ISO recipe
mentioned it among its own prerequisites, and `make all` did not build it.

`make verifica-programmi` closes both cases, and it does so by **looking at the
result rather than reading the Makefile**: for every `bin/<name>/` there must be
a `build/bin/<name>` or a `build/bin-cd/<name>`, for every `drivers/<name>/` a
`.drv` — except for the two declared exceptions (`net`, which is only protocol
headers, and `tty`, which is compiled into the kernel). Both ISOs run it
themselves before building, as an order-only prerequisite: if something is
missing the build stops and says which name to add, and to which list.

### The tools install themselves: `toolinst`

| | |
|---|---|
| `toolinst [root]`: copies the tools CD's `/exos` tree onto the disk | tested |
| Chooses by language: C mandatory, C++, FreeBASIC and OpenSSL on request | tested |
| Adds `/exos/bin` to the `PATH` entry of `[env]` in the target's `kernel.cfg` | tested |
| `-n` counts files and bytes without writing anything; `-p` changes the prefix | tested |
| Stops if the volume is read-only or is not ext2 | tested |

! **Copying the binaries into `/bin` and adding a PATH entry does not work**,
and this is the thing to know before anything else. Both the GCC driver and
`fbc` work out where their own parts live from **where their binary sits** —
`<my directory>/..` — not from PATH. You can read it in the `fbc -v` trace:

```
assembling: /cdrom/exos/bin/../bin/as --32 ...
            /cdrom/exos/bin/../lib/gcc/i386-exos/17.0.0/libgcc.a
```

Hence:

```
/cdrom/bin/gcc -c test.c        ->  cannot execute 'cc1'
/cdrom/exos/bin/gcc -c test.c   ->  compiles
```

Same binary, same PATH, same command line: only where it is launched from
changes. From `/bin/gcc` the prefix becomes `/` and it looks for
`/libexec/gcc/…`, `/lib/gcc/…`, `/include/freebasic`, which do not exist — and
the message that comes out talks about missing headers while the fault is in
the path. So `toolinst` copies **the whole tree, keeping its shape**, and puts
its `bin` on the PATH.

! **The target disk must be ext2.** Writing long names on FAT is not there
yet, and the tree is full of names 8.3 cannot hold (`bits/stdc++.h`,
`libstdc++.a`): the copy would succeed and the compiler would no longer find
its own headers, which are on the disk under a different name. `toolinst` looks
at the mount's filesystem and says so before starting, instead of letting you
find out 50 MB later.

The optional groups are defined by the paths to **skip**, not by the ones to
copy: a new file on the CD lands on the disk along with everything else, and
the only way to lose it is to have written it into the exclusion list.

### Paths and messages: say one thing, and say it true

| | |
|---|---|
| A missing command prints **one** message, not one per `PATH` entry | tested |
| `./myprog` and `sub/myprog` run: `PATH` applies to bare names only | tested |
| A file that exists but is not an ELF says so, instead of posing as absent | tested |
| FAT12 refuses paths deeper than one level instead of flattening them | tested |
| `cp`: `-y`, per-file confirmation, `t` = all, progress during `-r` | tested |

Four different ways of giving a wrong answer while looking like a right one.

**Six red lines for one mistyped command.** The shell probed `PATH` by calling
`spawn()` on every entry and using the failure as the answer; the kernel
reported "file not found" as `LOG_ERROR`, which prints regardless of
`loglevel`. Now the shell asks *"is it there?"* with an `open` — as
`spawn_cerca_path()` in the libc already did — and in the kernel an absent file
is no longer an error: it is the answer to a question, and whoever asked
reports it.

**`./myprog` would not start.** The choice between `PATH` and a direct path was
made on `prog[0] != '/'`. The right rule is the `execvp` one: search `PATH`
only for a name with **no slash** in it. With the first-character test
`./myprog` became `/bin/./myprog` — and when `/bin` held a namesake, **that
other one** ran, with nothing to say so.

**`cat /bin/test/t.txt` read `/test/t.txt`.** FAT12 built the directory part of
the path and then kept only its last component, looking it up in the root: any
made-up prefix worked as long as it ended with the name of a real directory.
The same flaw, in a different guise, made `stat("/bin/hello")` answer with the
root's `/hello` — a different file, of a different size. The driver still
handles one level only, as before; the difference is that a path it cannot
represent now yields "not found" instead of a file other than the one asked
for.

**`cp` would not overwrite.** An existing file made the copy fail, and on a
recursive tree a single shared file forced you to redo everything by hand. Now
it asks — `s`, `n`, or `t` for all the remaining ones — and `-y` answers yes to
all of them up front. A skipped file does not count as an error: the copy did
what it was told. With `-r` every file is printed as it is copied, because on a
floppy a tree of a few dozen files is minutes during which nothing used to
appear, and a silent program and a stuck program look too much alike.

### Networking — from the PCI bus to an FTP client

| | |
|---|---|
| PCI enumeration in userspace (`/dev/pci.drv`, `netdetect`) | tested |
| NE2000 driver in ring3 (`/dev/ne2k.drv`, `nettest`) | tested |
| ARP, IPv4, ICMP — `ping` | tested |
| UDP | tested |
| DHCP client (`dhcp`) | tested |
| DNS resolver in libc, A records (`host`) | tested |
| TCP: active open, send, receive, close (`tcptest`) | tested |
| Passive-mode FTP client, `get`/`put`/`ls`/`cd` (`ftp`) | tested |
| Interactive Telnet client with option negotiation (`telnet`) | tested |
| Manual configuration and ARP table (`ipcfg`, `ipcfg -r`) | tested |
| WiFi manager `wifid`, `wifi`, desktop icon (simulated card only) | tested |
| WPA/WPA2/WEP security, `lib/exwifi` (host test vectors) | tested |
| WiFi drivers for real chips | to do |
| DHCP lease renewal | to do |
| Reassembly of out-of-order TCP segments | to do |
| PCnet driver (Am79C970/C973), a bus master with real DMA | tested |
| `SYS_DMA_ALLOC`: contiguous memory for a bus master | tested |

When something is missing, every network command prints **the whole chain**
and **the next command to type** instead of just an error message.

### CPU — SSE, SSE2, SSE3, MMX

| | |
|---|---|
| Feature detection via CPUID, with the EFLAGS ID-bit test first | tested |
| State saving: FXSAVE where available, FNSAVE on old CPUs | tested |
| Enabling CR4.OSFXSR / OSXMMEXCPT when SSE is present | tested |
| MMX: no work needed, MM0-MM7 alias ST0-ST7 | tested |
| Running on a real 486 and Pentium MMX | to be tested |

The FNSAVE path is what lets the kernel run on CPUs without SSE; it was
exercised by forcing the slow path in QEMU, not on a physical 486.

### Filesystems

| | |
|---|---|
| Booting from CD: FAT12 is no longer probed on the CD-ROM | tested |
| VFAT long names, **reading**, on FAT16 and FAT32 | tested |
| Real file dates and times on FAT, ext2 and ISO 9660 | tested |
| Date and time stamped on files created on the floppy | tested |
| `mkfs` picks FAT16 below 2 GB and FAT32 above, on its own | tested |
| VFAT long names, **writing** | to do |

### Shell and commands

| | |
|---|---|
| Command history with the up/down arrow keys | tested |
| `/boot/autoexec.sh` run by `/bin/sh` at startup | tested |
| `ls`: `-h`, `-a`, `-d`, `-mc`, `-md`, `-p` | tested |
| `install -a`: lists the changed files and offers to update them | tested |
| `hwconfig`: analyses the machine and writes kernel.cfg and autoexec.sh | tested |
| Keyboard layouts: `us it fr de es uk`, with AltGr | `us`/`it` tested |
| Arguments with spaces between quotes (`cp "my file.txt"`) | tested |
| `help helpconfig`: how to bring drivers up, with the current state | tested |
| Backspace no longer eats the prompt nor leaves invisible characters | tested |
| `!silenced` in scripts: hides the commands, not their output | tested |
| `source file.sh`, and `.sh` files runnable by name | tested |

### libc

| | |
|---|---|
| `printf` with `%f`, `%e`, `%g`: 18 significant digits, round half to even | tested |
| Global constructors `.init_array` and destructors `.fini_array` | tested |
| `realloc` growing in place — before, it never grew | tested |
| `gettimeofday` monotonic, anchored to the clock exactly once | tested |
| 64-bit `time_t` | tested |
| Temporary files follow `TMPDIR`, no longer only the root | tested |
| 128-sector disk cache: `cc1` from 19.61 s to 10.19 s | measured |
| 276 automated checks in `libctest` | tested |

### Compilation chain

| | |
|---|---|
| Native `as` and `ld` (binutils 2.44) | tested |
| `cc1`: compiles C and produces assembly inside EX-OS | tested |
| Target runtime on the CD (`crt0.o`, `libc.a`, `libgcc.a`) | tested |
| `as` + `ld` link a real C program together with the archives | tested |
| **`gcc` as the driver, chaining cc1 → as → collect2 → ld** | **tested** |
| **`gcc` finds the system headers on its own, with no `-I`** | **tested** |
| **`g++`: the same chain in C++, with libstdc++ and exceptions** | **tested** |
| FreeBASIC: `fbc` finds its own `.bi` files on its own | tested |
| FreeBASIC: final link (fbc emits Linux options) | to do by hand |
| TLS/SSL as a userspace library (OpenSSL 4.1.0, `openssl` program) | tested |
