<div align="center">

# Open firmware for the Mahlkönig E64 WS

**A full replacement for the stock firmware.**<br>
Its own Linux, programs and screens, a local web app, and updates only my key can sign. Everything the stock grinder does except its cloud, plus recipe names and Grind by Sync.

[![Donate with Bitcoin, Lightning, Ethereum, Zcash or Monero](https://img.shields.io/badge/Donate-Bitcoin%20%C2%B7%20Lightning%20%C2%B7%20Ethereum%20%C2%B7%20Zcash%20%C2%B7%20Monero-f7931a?logo=bitcoin&logoColor=white)](https://tylerfeldstein.us/?tip=1)
[![Buy me a coffee](https://img.shields.io/badge/Buy%20me%20a-coffee-ffdd00?logo=buymeacoffee&logoColor=black)](https://buymeacoffee.com/tylerfeldstein)
[![Hire me](https://img.shields.io/badge/hire-me-0a7ea4)](https://tylerfeldstein.us)
[![Licence: Unlicense](https://img.shields.io/badge/licence-Unlicense-blue)](LICENSE)
[![No cloud](https://img.shields.io/badge/cloud-none-2ea44f)](#what-you-get)
[![Runs on my grinder](https://img.shields.io/badge/runs%20on-my%20grinder-6f42c1)](#safety)

<img src="guide/images/main-name.png" alt="The main screen: a named recipe, 19.0 g by weight, at 69 µm" width="32%">
<img src="guide/images/web-home.png" alt="The web app's home page: the scale live, the disc distance, the last grind" width="32%">
<img src="guide/images/main-wendougee-question-coarser.png" alt="The Data S asking to grind coarser" width="32%">

</div>

The stock firmware wants a cloud account, names recipes "Recipe 1" to "Recipe 6", and installs any update its maker signs. This replaces it, whole: a new Linux, new programs, new screens, a web app, and updates that only your own key can sign.

It installs over Wi-Fi. No screwdriver, no programmer, no opening the case.

## What you get

- **Grinding, unchanged.** By weight, by time and by hand, the purge, portafilter detection, the calibrations, the setup and dial-in wizards. The algorithms are the stock's own, read from its code, so a dose lands where it did before.
- **Recipes with names.** "Morning flat white", not "Recipe 3". Typed on the panel's own keyboard or in the browser.
- **Grind by Sync.** After a shot, the next one's grind moves by itself, driven by a **Wendougee Data S** or a **Bookoo** scale over Bluetooth. The Data S asks before it moves anything. No server in between.
- **A web app on your own network.** HTTPS, light and dark, phone and desktop. Every page the panel has, plus a grind log, a live scale, and a download of your whole database.
- **A local API.** HTTP, and a WebSocket that pushes the grinder's state as it changes. Script it, graph it, wire it into whatever you like. It can drive the discs; it never starts a grind on its own.
- **Signed A/B updates.** A new version goes into the slot you aren't running. If it doesn't come up, the old one boots again by itself.
- **Key-only SSH.**

What it doesn't do: phone home, ask for an account, collect "usage data", or accept firmware from anyone but you.

## Screens

| Every menu, in the stock's look | Recipes, named | The disc distance |
|---|---|---|
| ![The main menu](guide/images/menu-main.png) | ![The recipe list](guide/images/menu-recipes.png) | ![The disc distance screen](guide/images/disc-distance.png) |

| Grind by Sync, Data S | Grind by Sync, Bookoo | Dial-in wizard |
|---|---|---|
| ![The Data S suggests grinding finer](guide/images/main-wendougee-finer.png) | ![A shot on the Bookoo scale](guide/images/grind-by-sync-bookoo-shot.png) | ![The dial-in wizard](guide/images/wizard-dial-in-shot.png) |

| The web app | Grind by Sync, in the browser | On your phone |
|---|---|---|
| ![The web app's recipes](guide/images/web-recipes.png) | ![The Grind by Sync page](guide/images/web-grind-by-sync.png) | ![The web app on a phone](guide/images/web-home-phone.png) |

Every screen and every page is in [the guide's gallery](guide/appendix-screens.md).

## Safety

This replaces the operating system on an expensive grinder. It was built so that every step can be undone.

- **Two system slots.** Ours goes into the spare one, beside the stock system, and you try it there first. A slot that won't start falls back to the other by itself.
- **A hardware watchdog.** If the control program dies, the board resets in about 30 seconds. With two slots, that's a recovery, not a brick.
- **The burrs stay in range.** The discs only ever go where the stock would send them, and a watcher stops the motor if the program driving it dies.
- **The radio can't be bricked.** The Wi-Fi and Bluetooth chip keeps its boot code in silicon, and its original firmware is backed up and put back automatically if ours doesn't work out.
- **A screen that crashes never leaves a motor running.** The panel and the motors are separate programs.

It runs on my grinder, alone, in both slots. That is one grinder; yours may differ, and the guide says where.

## Get it on your grinder

**You need:** an E64 WS on stock firmware `V01.16` build 24 or `V01.14-2` (or already on ours), a computer with Docker, `ssh`, `python3` and OpenSSL, about 20 GB free and an afternoon.

**1. Make your two keys.** One signs your updates, one lets you in over SSH. They never leave your computer.

```bash
mkdir -p ~/.config/coffee
openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:4096 -out ~/.config/coffee/swupdate-key.pem
ssh-keygen -t ed25519 -N '' -f ~/.config/coffee/grinder-key
```

**2. Build it.** From this folder. The first build takes a few hours; run it in the background.

```bash
sh os/build.sh
python3 -I update/package.py os/out os/out/coffee.swu
```

**3. Put it on.**

- **On the stock firmware:** [chapter 0](guide/00-from-stock.md) tries ours in the spare slot first, then replaces the stock once you've lived with it.
- **Already on ours:** drop `os/out/coffee.swu` on the web app's **Firmware** page. [Chapter 2](guide/02-install.md) has the SSH way; [chapter 5](guide/05-operate-and-recover.md) has every way out if something goes wrong.

## Docs

- **[The guide](guide/README.md)**: build, install, the radio module, Grind by Sync, daily use and recovery, with every screen and every command.
- **[Research](research/README.md)**: what it all rests on, each fact tagged with where I learnt it. [The hardware map](research/hardware.md), the only way the code reaches the hardware, [the architecture](research/architecture.md), [every part in full](research/parts.md), and the Data S's and the Bookoo scale's links.
- **[Contributing](CONTRIBUTING.md)**: how a change gets in. Every one runs on a real grinder first. Everybody who takes part follows
  the [Code of Conduct](CODE_OF_CONDUCT.md).
- **[Security](SECURITY.md)**: how to report a security problem without telling everybody first.
- **[Accessibility](ACCESSIBILITY.md)**: what there is for people who see, hear or press buttons differently.

## Donate

It's free, and it stays that way. My bank account is open source too: anyone can look, and there's not much to see. If this firmware grinds your coffee, toss a few sats my way. It keeps me fed, and it keeps me tinkering until someone hires me.

Better yet, hire me. My grinder has steady work now; I'd like some too. I rewrote a grinder's entire firmware for fun, so imagine what I'd do for a salary: [tylerfeldstein.us](https://tylerfeldstein.us).

<table>
  <tbody>
  <tr>
    <td align="center" width="33%">
      <a href="https://tylerfeldstein.us/?tip=bitcoin"><picture>
        <source media="(prefers-reduced-motion: reduce)" srcset="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/bitcoin.png">
        <img src="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/bitcoin.webp" width="130" alt="A gold Bitcoin that turns">
      </picture></a><br>
      <a href="https://tylerfeldstein.us/?tip=bitcoin"><img src="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/bitcoin-button.png" width="130" alt="Donate Bitcoin"></a><br>
      <sub>On-chain</sub>
    </td>
    <td align="center" width="33%">
      <a href="https://tylerfeldstein.us/?tip=lightning"><picture>
        <source media="(prefers-reduced-motion: reduce)" srcset="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/lightning.png">
        <img src="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/lightning.webp" width="130" alt="A violet and gold Lightning coin that turns">
      </picture></a><br>
      <a href="https://tylerfeldstein.us/?tip=lightning"><img src="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/lightning-button.png" width="130" alt="Donate Lightning"></a><br>
      <sub>Instant</sub>
    </td>
    <td align="center" width="33%">
      <a href="https://tylerfeldstein.us/?tip=ethereum"><picture>
        <source media="(prefers-reduced-motion: reduce)" srcset="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/ethereum.png">
        <img src="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/ethereum.webp" width="130" alt="A blue and silver Ethereum coin that turns">
      </picture></a><br>
      <a href="https://tylerfeldstein.us/?tip=ethereum"><img src="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/ethereum-button.png" width="130" alt="Donate Ethereum"></a><br>
      <sub>On-chain</sub>
    </td>
  </tr>
  </tbody>
  <tbody>
  <tr>
    <td align="center" width="33%">
      <a href="https://tylerfeldstein.us/?tip=zcash"><picture>
        <source media="(prefers-reduced-motion: reduce)" srcset="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/zcash.png">
        <img src="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/zcash.webp" width="130" alt="A black and gold Zcash coin that turns">
      </picture></a><br>
      <a href="https://tylerfeldstein.us/?tip=zcash"><img src="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/zcash-button.png" width="130" alt="Donate Zcash"></a><br>
      <sub>Shielded</sub>
    </td>
    <td align="center" width="33%">
      <a href="https://tylerfeldstein.us/?tip=monero"><picture>
        <source media="(prefers-reduced-motion: reduce)" srcset="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/monero.png">
        <img src="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/monero.webp" width="130" alt="A copper and silver Monero coin that turns">
      </picture></a><br>
      <a href="https://tylerfeldstein.us/?tip=monero"><img src="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/monero-button.png" width="130" alt="Donate Monero"></a><br>
      <sub>Private</sub>
    </td>
    <td align="center" width="33%">
      <a href="https://buymeacoffee.com/tylerfeldstein"><picture>
        <source media="(prefers-reduced-motion: reduce)" srcset="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/latte.png">
        <img src="https://raw.githubusercontent.com/tylerfeldstein/tylerfeldstein/main/images/donate/latte.webp" width="130" alt="A latte in a double-walled glass that turns">
      </picture></a><br>
      <a href="https://buymeacoffee.com/tylerfeldstein"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" width="130" alt="Buy me a coffee"></a><br>
      <sub>Card</sub>
    </td>
  </tr>
  <tr>
    <td align="center" colspan="3">Pick a coin to get its payment details and QR code.</td>
  </tr>
  </tbody>
</table>

## Licence

My code is public domain: the [Unlicense](LICENSE). Not covered, as [NOTICE](NOTICE) says: the stock's icons in `programs/screen/art/icons/`, the typeface D-DIN (Datto's, SIL OFL 1.1), whatever the build downloads, and the panel's kernel driver, which is GPL-2.0-only.

Not affiliated with, or endorsed by, the grinder's maker. Their name is here only to say which hardware this runs on.
