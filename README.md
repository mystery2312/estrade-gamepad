# Estrade Virtual Gamepad

An open-source virtual Xbox controller for Windows 10 (2004 and later) and 11, 64-bit. It takes the place of
[ViGEmBus](https://github.com/nefarius/ViGEmBus), whose development ended in 2023, for programs such as
[Sunshine](https://github.com/LizardByte/Sunshine) that turn a remote controller into a local one.
Made for [Estrade](https://github.com/mystery2312/estrade-app); usable without it.

*[En français plus bas.](#en-français)*

**Status: under construction, do not install yet.** The code is written, but it has not been compiled or run on a real
Windows so far. No release until it has.

## What it does

- **Same door as ViGEmBus.** It answers ViGEmBus's own interface, so existing programs work without any change.
- **Nothing in the kernel.** It is a user-mode driver (UMDF2) on top of Windows' Virtual HID Framework. If it fails,
  Windows restarts it; it cannot cause a blue screen by itself.
- Up to 16 controllers (XInput games see four), with rumble. When a program closes or crashes, its controllers go away.

Games see an Xbox Series controller, handled by Windows' own Xbox driver. What it does not do: DualShock 4
(refused, like a missing feature), 32-bit or ARM Windows.

## Install

Unzip a release, then in an administrator PowerShell:

```
powershell -ExecutionPolicy Bypass -File driver.ps1 install
```

`remove` instead of `install` undoes everything. If ViGEmBus is present it is put to sleep, because only one driver
can answer, and woken up again by `remove`.

### About the signature

Windows requires drivers to be signed. Instead of asking you to trust a key kept by us, the script makes one **on your
PC**, signs the package, and **destroys the private key at once**. The certificate left in Windows' trusted
list can therefore never sign anything else. `remove` takes it out.

## Build and test

Visual Studio 2022 and the Windows Driver Kit, then `tools/build.ps1`. `tests/logic.cpp` runs anywhere;
`tests/windows.cpp` needs the driver installed and drives it through the untouched ViGEmClient library while reading
the result through XInput, as a game does.

## Credits

MIT licence. The interface comes from ViGEmBus / ViGEmClient (Nefarius Software Solutions e.U. and contributors). The
report descriptor, the report queue, the INF and the idea of a user-mode filter above VHF come from
[libvirtualgamepad](https://github.com/Nonary/libvirtualgamepad) (Chase Payne). This project is affiliated with neither,
nor with Microsoft.

---

## En français

Une manette Xbox virtuelle et libre pour Windows 10 (2004 et plus) et 11, 64 bits. Elle prend la place de ViGEmBus, dont le
développement s'est arrêté en 2023, pour les programmes comme Sunshine. Faite pour Estrade, utilisable sans lui.

- Elle répond à la même interface que ViGEmBus : les programmes existants marchent sans changement.
- Rien ne tourne dans le noyau de Windows : si elle tombe, Windows la relance.
- Jusqu'à 16 manettes, avec les vibrations. Pas de DualShock 4.

**État : en construction, ne pas installer.** Le code est écrit, mais il n'a encore été ni compilé ni essayé sur un vrai
Windows.

Installer : décompresser, puis dans un PowerShell administrateur
`powershell -ExecutionPolicy Bypass -File driver.ps1 install` (`remove` défait tout). La signature exigée par Windows est
faite sur ton PC avec une clé détruite aussitôt : elle ne peut plus rien signer d'autre.
