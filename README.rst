f3 - Fight Flash Fraud
======================

f3 is a simple tool that tests flash cards capacity and performance to
see if they live up to claimed specifications. It fills the device with
pseudorandom data and then checks if it returns the same on reading.

F3 stands for Fight Flash Fraud, or Fight Fake Flash.

**Table of Contents**

-  `Examples <#examples>`__
-  `Installation <#installation>`__
-  `Other resources <#other-resources>`__

.. _examples:
.. highlight:: console

Examples
========

We'll use :code:`/dev/sdX` as a placeholder here, you need to replace 
:code:`X` with a lowercase letter so that it matches the device you
want to use.
:code:`lsblk` will show you an overview of your current devices.

Testing performance with f3read/f3write
---------------------------------------

Use these two programs in this order. f3write will write large files to
your mounted disk and f3read will check if the flash disk contains
exactly the written files::

    $ build/f3write /media/michel/5EBD-5C80/
    $ build/f3read /media/michel/5EBD-5C80/

Please replace "/media/michel/5EBD-5C80/" with the appropriate path. USB
devices are mounted in "/Volumes" on Macs.

If you have installed f3read and f3write, you can remove the "./" that
is shown before their names.

Quick capacity tests with f3probe
---------------------------------

f3probe is the fastest drive test and suitable for large disks because
it only writes what's necessary to test the drive. It operates directly
on the (unmounted) block device and needs to be run as a privileged
user::

    # build/f3probe --destructive --time-ops /dev/sdX

.. warning:: This will destroy any previously stored data on your disk!

Correcting capacity to actual size with f3fix
---------------------------------------------

f3fix creates a partition that fits the actual size of the fake drive.
Use f3probe's output to determine the parameters for f3fix::

    # build/f3fix --last-sec=16477878 /dev/sdX

Installation
============

Download and Compile
--------------------

The files of the stable version of F3 are
`here <https://github.com/AltraMayor/f3/tags>`__. The
following command uncompresses the files::

    $ unzip f3-10.0.zip

.. highlight:: bash

Compile stable software on Linux
--------------------------------

To build f3write and f3read::

    make

If you want to install f3write and f3read, run the following command::

    make install

To build f3probe, f3fix, and f3brew, see section "The extra applications for Linux".

Compile stable software on FreeBSD
----------------------------------

Install the following dependencies::

    sudo pkg install argp-standalone gmake

To build::

    gmake

If you want to install f3write and f3read, run the following command::

    make install

Compile stable software on Windows/Cygwin
-----------------------------------------

f3write and f3read can be installed on Windows, but currently f3probe, f3fix,
and f3brew `require Linux <#the-extra-applications-for-linux>`__.  To use them
on a Windows machine, use the `Docker Installation <#docker>`__.  For f3write
and f3read, read on.

If you haven't already, install the following Cygwin packages and their dependencies:

- `gcc-core`
- `make`
- `libargp-devel`

To build, you need special flags::

    export LDFLAGS="$LDFLAGS -Wl,--stack,4000000 -largp"
    make

If you want to install f3write and f3read, run the following command::

    make install

Compile stable software on Apple Mac
------------------------------------

f3write and f3read can be installed on Mac.  f3probe, f3brew, and f3fix
can be built from source on Mac (see `The extra applications on Mac
<#the-extra-applications-on-mac>`__).  For f3write and f3read, read on.

Using HomeBrew
~~~~~~~~~~~~~~

If you have Homebrew already installed in your computer, the command
below will install F3::

    brew install f3

Using MacPorts
~~~~~~~~~~~~~~

If you use MacPorts instead, use the following command::

    port install f3

Compiling the latest development version from the source code
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Most of the f3 source code builds fine using Xcode, the only dependency
missing is the GNU C library "argp". You can build argp from scratch, or
use the version provided by HomeBrew and MacPorts as "argp-standalone"

The following steps have been tested on OS X El Capitan 10.11.

1) Install Apple command line tools::

       xcode-select --install

See http://osxdaily.com/2014/02/12/install-command-line-tools-mac-os-x/
for details.

2) Install Homebrew or MacPorts

   HomeBrew::

     /usr/bin/ruby -e "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/master/install)"

   See https://brew.sh/ for details.

   MacPorts: https://www.macports.org/install.php

3) Install argp library::

       brew install argp-standalone

   See https://formulae.brew.sh/formula/argp-standalone and
   https://www.freshports.org/devel/argp-standalone/ for more
   information.

   Or, for MacPorts::

     port install argp-standalone

   See https://trac.macports.org/browser/trunk/dports/sysutils/f3/Portfile
   for more information.

4) Build F3::

   When using Homebrew, you can just run::

       make

   When using MacPorts, you will need to pass the location where MacPorts
   installed argp-standalone::

       make ARGP=/opt/local

The extra applications on Mac
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

After following the steps above, build f3probe, f3brew, and f3fix with::

    make extra

Before running them, find the drive with ``diskutil list``,
and unmount its volumes, otherwise macOS refuses to open the drive::

    diskutil unmountDisk /dev/diskN

Run the applications as root on the whole disk, not on a partition
(``/dev/diskNsM``).  The raw device ``/dev/rdiskN`` is much faster than
``/dev/diskN``::

    sudo ./build/f3probe --destructive --time-ops /dev/rdiskN

f3brew resets USB drives on Mac like on Linux (f3probe never resets the
drive).  f3brew's default,
``--reset-type=0``, asks you to unplug and plug back the drive.
``--reset-type=1`` makes macOS re-enumerate the USB device, so no manual
action is needed::

    sudo ./build/f3brew --reset-type=1 /dev/rdiskN

A drive that is not USB, such as a built-in SD card slot, cannot be reset;
run f3brew with ``--reset-type=2`` for it::

    sudo ./build/f3brew --reset-type=2 /dev/rdiskN

f3fix does not use libparted on Mac.  It writes an MBR (``--disk-type=msdos``,
the default) or a GPT (``--disk-type=gpt``) with a single partition, and
formats it with the system's ``newfs_msdos`` (``--fs-type=fat32``, the
default) or ``newfs_exfat`` (``--fs-type=exfat``).  An MBR cannot address
drives beyond 2 TB; use ``--disk-type=gpt`` for them.  f3fix refuses
to run if any volume of the drive is mounted::

    sudo ./build/f3fix --last-sec=16477878 /dev/rdiskN
    sudo ./build/f3fix --disk-type=gpt --fs-type=exfat --last-sec=16477878 /dev/rdiskN

Docker
------

Quick Start
~~~~~~~~~~~

A pre-built `image <https://cloud.docker.com/repository/docker/peron/f3>`__
is available over at Docker Hub, ready to be used.  With docker started, just
run::

    docker run -it --rm --device <device> peron/f3 <f3-command> [<f3-options>] <device>

For example, to probe a drive mounted at /dev/sdX::

    docker run -it --rm --device /dev/sdX peron/f3 f3probe --destructive --time-ops /dev/sdX

Optionally, you can also build your own container *if* you don't want to use the
pre-built image.  From this directory, run::

    make docker

or::

    docker build -t f3:latest .


To run f3 commands using your newly built Docker image::

    docker run -it --rm --device <device> f3:latest <f3-command> [<f3-options>] <device>

    docker run -it --rm --device /dev/sdX f3:latest f3probe --destructive --time-ops /dev/sdX
    docker run -it --rm -v /path/to/mounted/device:/mnt/ f3:latest f3write /mnt/
    docker run -it --rm -v /path/to/mounted/device:/mnt/ f3:latest f3read /mnt/

Drive Permissions / Passthrough
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Getting the drive device to map into the Docker container is tricky for Mac and
Windows.  Passing through devices on Mac and Windows is a well-documented issue
(`[github]
<https://github.com/docker/for-mac/issues/3110#issuecomment-456853036>`__
`[stackexchange]
<https://devops.stackexchange.com/questions/4572/how-to-pass-a-dev-disk-device-on-macos-into-linux-docker/6076#6076>`__
`[tty]
<https://christopherjmcclellan.wordpress.com/2019/04/21/using-usb-with-docker-for-mac/#tldr>`__)
On Linux it should just work, but on Mac or Windows, Docker tends to map the
drive as a normal directory rather than a mounted drive and you will get an
error like :code:`f3probe: Can't open device '/opt/usb': Is a directory`, that
is if you can map it at all.

To solve this, we can use docker-machine to create a VirtualBox VM
(boot2docker), in which to run the Docker container.  Since VirtualBox *can*
handle device pass-through, we can pass the device through to the VirtualBox VM
which can then pass the device through to the Docker container.  Milad Alizadeh
wrote up some good instructions `here
<https://mil.ad/blog/2018/access-usb-devices-in-container-in-mac.html>`__
which are geared towards USB devices, but it shouldn't be too hard to adapt to
other drive types.  Here's what I typed into my Mac terminal (probably
similar for Windows, but untested)::

    docker-machine create -d virtualbox default
    docker-machine stop
    vboxmanage modifyvm default --usb on
    docker-machine start
    vboxmanage usbfilter add 0 --target default --name flashdrive --vendorid 0x0123 --productid 0x4567
    eval $(docker-machine env default)


For the usbfilter add command, note that the "name" argument is the new name
you're giving the filter so you can name it whatever you want.
:code:`--vendorid` and :code:`--productid` can be found on Mac in "System
Information" under "USB". You can also try searching for the right device in
:code:`vboxmanage list usbhost`.

Alternatively, you may opt to add the device through the VirtualBox GUI
application instead::

    docker-machine create -d virtualbox default
    docker-machine stop
    # open VirtualBox and manually add the drive device before proceeding to the next command
    docker-machine start
    eval $(docker-machine env default)

Once you've run the above commands, unplug and replug the flash drive and run::

    docker-machine ssh default "lsblk"

to list the devices. Search for the correct drive - the "SIZE" column may be
helpful in locating the device of interest. For example, :code:`sdb` is a common
mount point for a USB drive.  Now you should be able to run the command from
Quick Start::

    docker run --rm -it --device /dev/sdX peron/f3 f3probe --destructive --time-ops /dev/sdX

You may find it useful to enter a bash prompt in the Docker container to poke
around the filesystem::

    docker run --rm -it --device /dev/sdX peron/f3 bash

so that you can run commands like :code:`ls /dev/*`.

The extra applications for Linux
--------------------------------

Install dependencies
~~~~~~~~~~~~~~~~~~~~

f3probe and f3brew require version 1 of the library libudev, and f3fix
requires version 0 of the library libparted to compile. On Ubuntu, you
can install these libraries with the following command::

    sudo apt-get install libudev1 libudev-dev libparted-dev

If you are running a version of Ubuntu before 20.04.1, replace the package `libparted-dev`
on the command line above with `libparted0-dev`.

On Fedora, you can install these libraries with the following command::

    sudo dnf install systemd-devel parted-devel

Compile the extra applications
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

::

    make extra

.. note::
   - The extra applications are compiled and tested on Linux and
     macOS; see section "The extra applications on Mac".
   - Please do not e-mail me saying that you want the extra
     applications to run on your platform; I already know that.
   - If you want the extra applications to run on your platform, help
     to port them, or find someone that can port them for you. If you
     do port any of them, please send me a patch to help others.
   - The extra applications are f3probe, f3brew, and f3fix.

If you want to install the extra applications, run the following
command::

    make install-extra

Other resources
===============

Graphical User Interfaces
-------------------------

Thanks to our growing community of flash fraud fighters,
we have the following graphical user interfaces (GUI) available for F3:

`F3-Gui <https://dantavares.github.io/f3-gui/>`__ It's a GUI for Linux using Flatpak. 
It already includes ``f3write``, ``f3read``, ``f3probe``, and ``f3fix``. Other features 
include automatically formatting the newly fixed partition using ``f3fix``. Author:
Daniel Tavares.

`F3 QT <https://github.com/zwpwjwtz/f3-qt>`__ is a Linux GUI that uses
QT. F3 QT supports ``f3write``, ``f3read``, ``f3probe``, and ``f3fix``. Author:
Tianze.

`F3XSwift <https://github.com/vrunkel/F3XSwift>`__ is a Mac GUI. F3XSwift supports ``f3write`` and ``f3read``. Author:
Volker Runkel.

`Fake-USB-Tester <https://github.com/shampuan/Fake-USB-Tester>`__ is a Linux GUI 
written in Python and Qt5. Fake-USB-Tester supports ``f3write``, ``f3read``, 
and ``f3probe``. Author: shampuan.

Please support the above projects by testing them and giving feedback to their
authors. This will improve their code as it has improved mine.

Files
-----

- ``changelog`` - Change log for package maintainers
- ``man/f3read.1`` - Man page for f3read and f3write

  In order to read this manual page, run ``man build/f3read.1``.
  To install the page, run
  ``install --owner=root --group=root --mode=644 man/f3read.1 /usr/share/man/man1``.

- ``LICENSE`` - License (GPLv3)
- ``Makefile`` - make(1) file
- ``README`` - This file
- ``src/*.h`` and ``src/*.c`` - C code of F3
- ``flake.nix`` - nix package manager configuration allowing automatic building and or installation of repository contents.
- ``flake.lock`` - specifies build dependency package versions so the nix package manager can build f3

Bash scripts
------------

Although the simple scripts listed in this section are ready for use,
they are really meant to help you to write your own scripts. So you can
personalize F3 to your specific needs:

- ``scripts/f3write.h2w`` - Script to create files exactly like H2testw.

  Use example: ``scripts/f3write.h2w /media/michel/5EBD-5C80/``.

- ``scripts/log-f3wr`` - Script that runs f3write and f3read, and records
  their output into a log file.

  Use example: ``scripts/log-f3wr log-filename /media/michel/5EBD-5C80/``.

- ``scripts/f3-drive-test-macos.sh`` - macOS-only script that erases a drive,
  fills it with f3write, optionally waits or asks you to replug it, and then
  runs one or more f3read passes, logging everything to ``~/f3-logs/``.

  It takes a disk identifier rather than a mount point, refuses internal
  disks and partitions, and requires you to confirm before erasing anything.
  Along with each run it records the drive's USB location ID and serial
  number, so the physical drive, the volume, and the port it was plugged
  into all match up in the log afterwards.

  The cooldown and repeat-read options are there for drives that pass a
  write but fail a read under sustained I/O: running the same drive with
  and without a pause between the passes tells you whether the failure
  depends on how warm the drive is.

  Use example: ``sudo scripts/f3-drive-test-macos.sh disk8 DRIVE4``.

  Use example: ``sudo scripts/f3-drive-test-macos.sh disk8 DRIVE4 --cooldown 1800 --reads 3``.

- ``scripts/f3-tools-test-macos.sh`` - macOS-only test suite for the F3
  tools themselves, not for a drive.  It runs every switch of f3write,
  f3read, f3probe, f3brew, and f3fix on a disk you give it, reads back the
  MBR or GPT that f3fix wrote and checks its CRCs, checks that bad input is
  rejected, and tests the f3brew USB reset.  It **erases the disk**, refuses
  internal disks, and needs you to type the disk name to continue.  Build
  the tools first with ``make && make extra``.

  Use example: ``sudo scripts/f3-tools-test-macos.sh /dev/diskN``.

  Use example: ``sudo DESTRUCTIVE=1 MANUAL=1 scripts/f3-tools-test-macos.sh /dev/diskN probe brew``.

  ``scripts/verify_table.py`` is a helper of this script.

- ``scripts/f3-tools-test-linux.sh`` - the Linux counterpart of the script
  above.  It takes ``/dev/sdX`` (or ``/dev/mmcblkN``), refuses the root disk
  and non-removable disks, formats the partition that f3fix creates with
  ``mkfs.vfat`` because f3fix does not format on Linux, and checks that
  f3fix rejects ExFAT.  It needs ``util-linux``, ``dosfstools``, and
  ``parted``.  Both scripts number each test, time it, and print the total
  time.  f3probe ``--min-memory`` can take hours on a 32 GB card.

  Use example: ``sudo scripts/f3-tools-test-linux.sh /dev/sdX``.

  Use example: ``sudo DESTRUCTIVE=1 MANUAL=1 scripts/f3-tools-test-linux.sh /dev/sdX probe brew``.

Please notice that all scripts and use examples above assume that
f3write, f3read, and the scripts are in the same folder.
``scripts/f3-drive-test-macos.sh`` and ``scripts/f3-tools-test-macos.sh`` are
the exceptions: it looks for f3write
and f3read in your ``PATH`` first, and falls back to the ``build/``
directory of this repository.

Flakyflash
----------

If your flash isn't fraudulent (or you've run f3fix to "fix" it) but
you're still seeing some sporadic data corruption, then you may have
"flaky flash." If your flash is formatted using the FAT file system,
then you can use `Flakyflash <https://github.com/whitslack/flakyflash>`__
to find the flaky data clusters and mark them as bad in the FAT. This
may allow you to get a little more use out of your flash, but you
should still consider it as failing and replace it ASAP.
