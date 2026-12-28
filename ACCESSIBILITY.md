# Accessibility

There are two ways to use the grinder: the panel on its front, and the web app on a phone or computer. This page says what is there for
people who see, hear or press buttons differently, where it falls short, and how to tell me about something that is in your way.

The measure for the web app is [WCAG 2.2](https://www.w3.org/TR/WCAG22/), level AA.

## What is there

**In the web app**

- [Its design rules](programs/app/design.md) ask for AA contrast in the light and the dark theme, a visible focus, targets of at least
  44 px, and every control working from the keyboard.
- Switches, choices and meters have names and say their state, and what an update is doing is announced.
- The theme follows your system until you pick one.
- All motion stops when reduced motion is turned on in your system.
- It has what the panel's menus have, so you can set the grinder up without the knob and the small screen.

**In the API**, the grinder's state comes as text over HTTP and a WebSocket. You could have a weight spoken, or show it as large as you
like.

**At the grinder**, recipes can have names, so you don't have to remember which number is which.

## Where it falls short

- The panel is small, and nothing reads it aloud. It is worked with a knob and two buttons.
- A grind can only be started at the grinder. That is for safety and stays that way.
- The panel and the web app are only in English.

## Tell me about a barrier

[Open an issue](https://github.com/tylerfeldstein/e64ws-open-firmware/issues/new/choose) and say what you wanted to do, where you got
stuck, and what you use, such as VoiceOver on an iPhone or a keyboard in Firefox. If you'd rather not write in public, use the Contact
page of [tylerfeldstein.us](https://tylerfeldstein.us). A barrier counts as a fault, like a wrong dose does.
