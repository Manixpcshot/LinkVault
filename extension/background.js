// LinkVault extension background worker.
// Handing a page to the desktop app uses the lv:// protocol:
//   lv://add?url=...&title=...&collection=...
// LinkVault registers that protocol (installer + app startup), so opening
// such a URL brings LinkVault forward with the Quick Add panel prefilled.

function lvUrl(url, title, collection) {
  const q = new URLSearchParams();
  q.set("url", url || "");
  if (title) q.set("title", title);
  if (collection) q.set("collection", collection);
  return "lv://add?" + q.toString();
}

// Open the lv:// URL in a throwaway tab: browsers ask the user once
// "Open LinkVault?" and hand the URL to the app; the tab goes away right after.
async function sendToLinkVault(url) {
  if (!url) return;
  try {
    const tab = await chrome.tabs.create({ url, active: false });
    setTimeout(() => {
      if (tab && tab.id != null) chrome.tabs.remove(tab.id).catch(() => {});
    }, 2000);
  } catch (e) {
    // Fallback: some browsers need a real navigation from a page context.
    try { await chrome.tabs.update({ url }); } catch (_) {}
  }
}

chrome.runtime.onInstalled.addListener(() => {
  chrome.contextMenus.create({
    id: "lv-save-page",
    title: "Save page to LinkVault",
    contexts: ["page"],
  });
  chrome.contextMenus.create({
    id: "lv-save-link",
    title: "Save link to LinkVault",
    contexts: ["link"],
  });
  chrome.contextMenus.create({
    id: "lv-save-selection",
    title: "Save selected text as link to LinkVault",
    contexts: ["selection"],
  });
});

chrome.contextMenus.onClicked.addListener(async (info, tab) => {
  if (info.menuItemId === "lv-save-page") {
    await sendToLinkVault(lvUrl(tab.url, tab.title, ""));
  } else if (info.menuItemId === "lv-save-link") {
    await sendToLinkVault(lvUrl(info.linkUrl, "", ""));
  } else if (info.menuItemId === "lv-save-selection") {
    const u = (info.selectionText || "").trim();
    if (u) await sendToLinkVault(lvUrl(u, "", ""));
  }
});

chrome.commands.onCommand.addListener(async (command) => {
  if (command !== "save-to-linkvault") return;
  const [tab] = await chrome.tabs.query({ active: true, currentWindow: true });
  if (tab) await sendToLinkVault(lvUrl(tab.url, tab.title, ""));
});

// Popup sends: { action: "save", url, title, collection }
chrome.runtime.onMessage.addListener((msg) => {
  if (msg && msg.action === "save") {
    sendToLinkVault(lvUrl(msg.url, msg.title, msg.collection));
  }
});
