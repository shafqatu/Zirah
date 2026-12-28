// SPDX-License-Identifier: GPL-3.0-or-later
// Every word the help page says, in one place. The other languages are in words/: the same
// keys, one file each, picked by the browser's language; a text one of them lacks comes in
// English. website/build.py puts the pictures' names in that language beside them (they're
// the desktop's own: src/language/translations). %1, %2 are filled in.
export const TEXTS = {
  en: {
    title: "Help a friend",
    intro: "They read out a number and three pictures. Type them here.",
    code: "The code",
    number: "The number",
    picture1: "First picture",
    picture2: "Second picture",
    picture3: "Third picture",
    change: "%1, %2. Press to change it",
    pictures: "Pictures",
    picturesAll: "256 of them. Type a name, or pick one.",
    picturesSome: "%1 pictures",
    picturesOne: "One picture",
    picturesNone: "No picture has that name. Ask your friend to say it again.",
    yourName: "Your name",
    ask: "Ask to come in",
    askWhy: "They say yes or no, and how much you may see.",
    duty: "Your friend decides what you may see. You’re responsible for what you do on their computer.",
    fact1: "Nothing to install",
    fact1Text: "Windows, a Mac, a tablet: a browser is enough.",
    fact2: "Straight from their computer",
    fact2Text: "The page only sets it up. Their screen doesn’t pass through it.",
    fact3: "You have to trust this page",
    fact3Text: "It comes from Zirah’s website. Between two Zirah computers, no page is needed.",
    foot: "This page keeps nothing: no cookies, no names, no codes.",
    footHome: "What is Zirah?",
    sent: "Your friend’s code is here already.",
    sentText: "Say who you are, and ask to come in.",
    needNumber: "The number is missing.",
    needPicture: "A picture is missing.",
    needName: "Say who you are: they see your name.",

    // Why the form is off
    cantReach: "This page can’t reach the meeting point yet.",
    cantReachText: "Two computers find each other at Zirah’s meeting point, and this browser won’t let this page open its address. From a computer with Zirah it works: open “Help a friend” there.",
    cantBrowser: "This browser can’t show another screen.",
    cantBrowserText: "Try a newer one: Firefox, Chrome, Edge or Safari.",
    cantFrame: "This page doesn’t work inside another page.",
    cantFrameText: "Somebody could be playing a trick on you. Open it by itself, from Zirah’s website.",
    cantLoad: "The page didn’t come through whole.",
    cantLoadText: "Load it again in a moment.",

    // On the way
    looking: "Looking for their computer…",
    lookingText: "This takes a few seconds.",
    trying: "The meeting point doesn’t answer. Trying again…",
    proved: "The code is right",
    provedText: "Now straight to %1’s computer…",
    door: "%1 sees that you’re here",
    doorText: "They say yes or no, and how much you may see.",
    step1: "Their computer is there",
    step2: "The code is right",
    step3: "They let you in",
    cancel: "Cancel",

    // Their screen
    whose: "%1’s screen",
    picture: "%1’s screen. Point with the mouse, press to draw a ring.",
    maySee: "You can look",
    mayPoint: "You can point and write",
    mayUse: "You can use it · %1 left",
    pausedState: "Paused",
    shaky: "The line is slow just now",
    give: "Give it back",
    clear: "Wipe it clean",
    point: "Point",
    draw: "Draw",
    note: "Write a note",
    file: "Send a file…",
    askUse: "Ask to use it",
    askingUse: "Asking…",
    use: "Use it",
    leave: "Leave",
    covered: "Covered",
    coveredText: "%1 has a window open that nobody else may see.",
    paused: "%1 paused",
    pausedText: "Nothing of their screen is shown for now.",
    keysHint: "Your keys go to %1’s computer. Ctrl, Alt and Shift together give them back to yours.",
    touchHint: "Tap to click, hold for the right button, and scroll with two fingers.",
    keysHintMac: "Your keys go to %1’s computer. Control, Option and Shift together give them back to yours.",
    noteWords: "Your note",
    noteGo: "Put it there",
    noteHint: "Press where the note should go.",
    noUse: "%1 would rather you keep pointing.",
    noLonger: "The mouse is %1’s again.",
    nowPoint: "%1 lets you point now.",
    nowUse: "%1 lets you use it.",
    nowSee: "%1 lets you only look now.",
    cleared: "%1 wiped the screen clean.",
    fileAsking: "%1 is being asked",
    fileGoing: "On its way to %1",
    fileDone: "%1 has it, in Downloads",
    fileNo: "%1 doesn’t want it",
    fileLost: "It didn’t go through",
    fileStop: "Stop",
    fileClose: "Close",
    fileEmpty: "Only single files can be sent, and not empty ones.",
    fileLarge: "“%1” is too large. 100 MB is the most.",
    fileFrom: "File from %1",

    // Afterwards
    again: "Try again",
    another: "Type another code",
    over_nobody: "Nobody is waiting there",
    over_nobodyText: "No Zirah computer waits with the number %2. A code lives for ten minutes: ask your friend to read it out once more, or to make a new one.",
    over_used: "Somebody used this code already",
    over_usedText: "A code is for one person, once. If that wasn’t you, tell your friend. They can make a new one.",
    over_wrong: "That wasn’t the code",
    over_wrongText: "The number or a picture was another one. One wrong try and a code is dead, so ask your friend to make a new one.",
    over_refused: "The meeting point isn’t available",
    over_refusedText: "It says no just now. Try again in a few minutes.",
    over_unreachable: "The meeting point can’t be reached",
    over_unreachableText: "Are you online? Some networks, at work or in a hotel, let only a few things through.",
    over_blocked: "The way is blocked",
    over_blockedText: "The code was right, but about one time in five a network won’t allow a straight way between two computers. Nothing is passed on through somebody else’s, so here are other ways. You need a new code for them.",
    over_lost: "The connection broke off",
    over_lostText: "To go on, ask your friend to make a new code.",
    over_bye: "%1 ended the visit",
    over_byeText: "Their screen isn’t shown here any more. You can’t come back without a new code.",
    over_sentaway: "%1 said no",
    over_sentawayText: "Nothing was shown. Ring them if you think it was a mistake; they can make a new code.",
    over_left: "You left",
    over_leftText: "%1’s screen isn’t shown here any more. You can’t come back without a new code.",
    over_rubbish: "That didn’t make sense",
    over_rubbishText: "The other computer sent things this page doesn’t know, so the visit was ended.",
    over_setup: "This didn’t work",
    over_setupText: "The page couldn’t get itself ready. Load it again, or try another browser.",
    way1: "The same Wi-Fi",
    way1Text: "If you can, go to the same place and use the same network.",
    way2: "A phone’s hotspot",
    way2Text: "One of you goes online through a phone instead.",
  },
};

/** The languages there are, by their files' names. */
export const LANGUAGES = "af ar ca cs da de es et fi fil fr hi hr hu id it lt lv ms nb nl pl ps pt pt_BR ro sk sl sv sw tr ur vi zh_CN".split(" ");
const OTHERS = { no: "nb", nn: "nb", tl: "fil", in: "id", zh: "zh_CN" };

/** The first of a browser's languages that there is; "en" for English and for none. */
export function pick(wanted) {
  for (const w of wanted ?? []) {
    const [first, ...more] = String(w).split(/[-_]/), l = first.toLowerCase();
    if (l === "en") return "en";
    const whole = more.map((m) => l + "_" + m.toUpperCase()).find((x) => LANGUAGES.includes(x));
    const one = whole ?? (LANGUAGES.includes(l) ? l : Object.hasOwn(OTHERS, l) && OTHERS[l]);
    if (one) return one;
  }
  return "en";
}

let words = {};
/** What's spoken: {lang, dir, names: the pictures' names, by id}. English until somebody learns another. */
export const spoken = { lang: "en", dir: "ltr", names: {} };

/** Fetches the visitor's language. Without it the page speaks English. */
export async function learn(language = pick(globalThis.navigator?.languages)) {
  if (language === "en") return;
  try {
    const answer = await fetch(new URL(`words/${language}.json`, import.meta.url)), got = await answer.json();
    if (!answer.ok || !got.texts || !got.names) return;
    words = got.texts;
    Object.assign(spoken, { lang: language.replace("_", "-"), dir: ["ar", "ps", "ur"].includes(language) ? "rtl" : "ltr", names: got.names });
  } catch { /* (English) */ }
}

/** A text in the visitor's language, with %1, %2 filled in. */
export function say(key, ...values) {
  const s = (Object.hasOwn(words, key) && typeof words[key] === "string" && words[key]) || TEXTS.en[key];
  if (s === undefined) throw new Error("no text " + key);
  return s.replace(/%([1-9])/g, (_, n) => values[n - 1] ?? "");
}
