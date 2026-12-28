# Security policy

## Which version gets fixes

The newest one, which is what is on the `main` branch. You build and sign your own image, so a fix reaches your grinder when you
[build it again and put it on](guide/02-install.md#putting-a-new-version-on).

## Report a problem

Please don't open an issue for a security problem, because everybody could read it before there is a fix. [Report it privately on
GitHub](https://github.com/tylerfeldstein/e64ws-open-firmware/security/advisories/new) instead. If you have no GitHub account, use the
Contact page of [tylerfeldstein.us](https://tylerfeldstein.us).

It helps to know:

- the firmware's version, from the web app's **Firmware** page
- what somebody could do, and what they need for it, such as being in your network or in Bluetooth range
- the steps that show it

Leave out your grinder's serial number. It is the admin's password until you set your own.

I look after this in my spare time. I'll answer you there, work out the fix with you, and publish it with a security advisory. The
advisory names you if you'd like that.

## What belongs here

- The grinder installs an update that your key didn't sign.
- Somebody without the admin's password can change the grinder over the network, or read more than the home page and the firmware in
  each slot.
- A website that is open in your browser can use the web app in your name.
- Something over the network or Bluetooth moves the discs or runs the motor when it shouldn't, or takes the discs out of their range.
- SSH lets somebody in without your key.
- A password or a key ends up in a log or in the download of the database.

Three things are the way they are on purpose, and [Reaching it](guide/05-operate-and-recover.md#reaching-it) explains them. The panel asks
for no password, so whoever stands at the grinder can use it. The admin's password is the serial number until you set your own, so set
one. The certificate is made by the grinder itself, so compare its fingerprint with the one on the panel before you accept it.

Your two keys, the one for updates and the one for SSH, are yours alone. If one gets into the wrong hands, I can't call it back: make a
new pair and build an image with it while the old one still lets you in.

A problem in the maker's own firmware, app or cloud belongs to the maker.
