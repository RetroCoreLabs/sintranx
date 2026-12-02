# GKS (ND 210753) hunt - 2026-12-02

Result: GKS was NOT found. No image, file, user, label or manual on this machine holds it.

## What was opened
- Walked the ND disc-image archive (skipping node_modules/.git), tried every file with extension .img .image .ndfs .bin .dsk .imd .td0 .raw .ima .hdd .tap .bare or none, size >= 8 KB, with ndfs-py NdfsFileSystem directly (not ndfs_scan.py).
- 466 opened as NDFS; 1606 refused.
- 69 zip/tar archives listed; the 13 that hold disc images were read in memory (no extract): 27 of 28 images opened. WD0-L.img inside the ND disc-image archive\HDD\WD0-L.zip refused (same as the loose copy).
- Nothing of type .IMD, .TD0, .tap, .7z (except the ND disc-image archive\Mega64\nd120_mega65_r6_20MHz_115200.7z, an FPGA build, not read) exists under the ND disc-image archive.

## Why images refused (1606)
- 1073 .bin: ROM / memory / segment dumps (e.g. nd-500-mon-j04-bank*.bin, ETHII RAM dumps, t\segments\*.bin). Not discs.
- ~480 files with no extension: loose ND files already extracted from packs (:BPUN, :PROG, :SYMB ...). Not discs.
- 50 .img/.image: BSD / ND-UNIX discs (BSD*.IMG, bsd\SMD0.IMG, WD0.IMG); Sun discs (my-sun2-s3.2-disk.img, SUN2_BSD.img); all-zero or empty (BIGDISK0-EMPTY, RAND.IMG, NDDISK11/12, disk22, n.img, ide-disk-2b.img 0 bytes); ND-10634A.image is UTF-16 text; HAWK0.img, WD-L.IMG odd start; and SINTRAN SCSI/SMD packs whose directory is not at page 0 (HDD\BIGDISK0.IMG, WD0.img, WD0-L.img, a.IMG, disk-dump-2k.img, moved\BIGDISK0*.IMG, img-backup copies, bigdisks\*). These last were NOT opened as a file system (library has no directory-offset option).
- For those 50 a raw byte search (bit 7 masked) was run for GKS, 210753, 65.019, 65.020, HP7475, TEK40/41, GRAPHIC. Only hits: "SET-GRAPHIC-MODE", a SINTRAN command name in the command table. No GKS bytes at all. This is a hint, not proof: an unopened pack is not enumerated.

## Name hits in opened images (users, files, labels)
Patterns: GKS 210753 GRAF GRAPH TEK 4014 4105 PLOT 7475 103240 GDS.
- No GKS, 210753, 4014, 4105, 7475, 103240, GDS hit anywhere.
- GRAFS (not GKS; an ND-100 1981 graphics package, Norwegian):
  - the disc-image archive, folder Frode/GRAFS Norsk versjonGRAFS-1, Norsk versjon, 5-5-81.img label GRAFS-1: (LASSE)GRAFS:BPUN 131446; (LASSE)MAIN-GRAFS:BPUN 57718; (LASSE)DB-GRAFS:BPUN 57718; (LASSE)DUMP-GRAFS:MODE 443
  - ...GRAFS-2...img label GRAFS-2 (no name hits)
  - ...GRAFS-3...img: (GRAFS-USER)INIT-DATA:PROG 15360, CLEAR-DEVICE:PROG 12288, DCON:PROG 119808
  - ...GRAFS-4...img: (GRAFS-USER)MERO:PROG 119808, CONO:PROG 119808
  - ...GRAFS-5...img: (GRAFS-USER)MTXT:PROG 119808, INDX:PROG 117760
- (FLOPPY-USER)GRAPHIC-TERM-B00:TEST 58368 and :FONT 3082 (terminal test program, product 210523) on: the ND disc-image archive\Frode\210523G02 (5.25 inch)\210523G02-XX-01D.img; the ND disc-image archive\S\210523E00-XX-01D.image (+ in 210523E00-XX-01D.zip); the ND disc-image archive\S\BACKUP.image; the ND disc-image archive\S\Nd-210523I01-XX-01D.img; the ND disc-image archive\S\fl.img; the ND disc-image archive\S\testprog\210523G02-XX-01D.img; ...\210523I01-XX-01D.img; ...\TPE-MON-A02.IMG; the ND disc-image archive\cv\1.img; cv\3.img; cv\BD.IMG; the ND disc-image archive\tingo\Nd-210523I01-XX-01D.img
- (NILS-M-NILSSEN)VALLEY-PLOT:SYMB 1482 - the ND disc-image archive\Frode2\Studio-54\Disk Images\NMN-VALLEY.img (a game).
- Noise: user (TEKST) (Norwegian "text") on SI1.img and 4 other packs incl. 110.2\HD00_imaged; TEKST-FIL:DUN on NMN-DUNGEON-4.img.

## Manuals / documents
- File names under the ND disc-image archive and the development folders matching GKS|210753|65.019|65.020|HP7475|103240|TEK4x: no ND GKS item. Unrelated: OpenVMS GKS kits (the development folders\Emulators\OpenVMS\OpenVMS Images\LPS.DIR\VSI-AXPVMS-GKS-V0703--1.ZIPEXE), Tektronix 4014 manual the development folders\RCL\RetroTerm\docs\spec\Tektronix\4014-um.pdf, MAME/SunOS t4014 sources.
- NDInsight text: only Installation/Product-Info/ND-210753-A1-EN.md and its README row; ND-9752-A1-EN.md line 73 "128 Kbyte EPROM GKS firmware" (TECHNOSTYLE CAD workstation); ND-NDSH02-03-EN.md line 20406 "RAM/ROM GKS". ND-40.004.7 Documentation Catalogue does not list ND-65.019 or ND-65.020.
- PDF contents were not text-searched (names only).
- Web: searches found nothing for ND-65.019 / ND-65.020 / 210753. ndwiki.org Documentation_list fetch was blocked (Anubis bot wall); bitsavers index could not be fetched. Candidates to look at by hand: https://ndwiki.org/wiki/Documentation_list, https://ndwiki.org/wiki/Online_manuals, https://ndwiki.org/wiki/Virtual_library, http://bitsavers.org/pdf/norskData/

## Not covered
- The SINTRAN packs that refused (directory not at page 0) were only byte-searched, not enumerated.
- the development folders images were not opened (only file names searched).
