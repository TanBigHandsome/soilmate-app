// IndexedDB storage for user-customized plant emoji animations (.mp4 & .gif).
// Stores binary Blobs directly in IndexedDB (never localStorage) so large files
// persist cleanly across reloads and browser restarts.

import { VIDEO_KEYS } from "./plantVideoConfig";

const DB_NAME = "soilmate_custom_emojis_v1";
const DB_VERSION = 1;
const STORE_NAME = "emoji_slots";

export const MAX_CUSTOM_EMOJI_BYTES = 20 * 1024 * 1024; // 20 MB per slot
const MIN_GIF_DURATION_MS = 1000;
const MAX_GIF_DURATION_MS = 30000;

function openDb() {
  return new Promise((resolve, reject) => {
    if (typeof window === "undefined" || !("indexedDB" in window)) {
      reject(new Error("IndexedDB is not supported in this browser."));
      return;
    }

    const request = window.indexedDB.open(DB_NAME, DB_VERSION);

    request.onupgradeneeded = () => {
      const db = request.result;
      if (!db.objectStoreNames.contains(STORE_NAME)) {
        db.createObjectStore(STORE_NAME, { keyPath: "slotKey" });
      }
    };

    request.onsuccess = () => resolve(request.result);
    request.onerror = () =>
      reject(request.error || new Error("Failed to open custom emoji database."));
  });
}

/**
 * Validate an uploaded file for custom plant face slots.
 * Supports .mp4 (video/mp4) and .gif (image/gif), up to 20 MB.
 */
export function validateEmojiFile(file) {
  if (!file) {
    return { valid: false, error: "No file selected." };
  }

  const name = typeof file.name === "string" ? file.name : "";
  const lowerName = name.toLowerCase();
  const mime = typeof file.type === "string" ? file.type.toLowerCase() : "";

  const isMp4 = mime === "video/mp4" || lowerName.endsWith(".mp4");
  const isGif = mime === "image/gif" || lowerName.endsWith(".gif");

  if (!isMp4 && !isGif) {
    return {
      valid: false,
      error: "Unsupported file format. Please upload an .mp4 video or .gif animation.",
    };
  }

  if (typeof file.size !== "number" || file.size <= 0) {
    return { valid: false, error: "The selected file appears to be empty." };
  }

  if (file.size > MAX_CUSTOM_EMOJI_BYTES) {
    const mb = (file.size / (1024 * 1024)).toFixed(1);
    return {
      valid: false,
      error: `File is too large (${mb} MB). Maximum allowed size is 20 MB per slot.`,
    };
  }

  return {
    valid: true,
    mediaType: isGif ? "gif" : "mp4",
    mimeType: isGif ? "image/gif" : "video/mp4",
    fileName: name || (isGif ? "custom.gif" : "custom.mp4"),
  };
}

/**
 * Parse the total loop duration (ms) of an animated GIF directly from its bytes.
 * Returns null for static 1-frame GIFs or unparseable files so callers fall back
 * cleanly to the slot's default duration.
 */
export async function parseGifDurationMs(blob) {
  try {
    const buffer = await blob.arrayBuffer();
    const bytes = new Uint8Array(buffer);
    if (bytes.length < 14) return null;

    // Verify GIF87a or GIF89a signature
    const header = String.fromCharCode(
      bytes[0],
      bytes[1],
      bytes[2],
      bytes[3],
      bytes[4],
      bytes[5]
    );
    if (header !== "GIF87a" && header !== "GIF89a") {
      return null;
    }

    let offset = 13;
    const packed = bytes[10];
    if ((packed & 0x80) !== 0) {
      const gctSize = 3 * (1 << ((packed & 0x07) + 1));
      offset += gctSize;
    }

    let totalMs = 0;
    let frameCount = 0;
    let pendingDelayMs = 100;

    const skipSubBlocks = () => {
      while (offset < bytes.length) {
        const blockSize = bytes[offset];
        offset += 1;
        if (blockSize === 0) break;
        offset += blockSize;
      }
    };

    while (offset < bytes.length) {
      const introducer = bytes[offset];
      offset += 1;

      if (introducer === 0x3b) {
        // GIF Trailer
        break;
      }

      if (introducer === 0x21) {
        // Extension block
        if (offset >= bytes.length) break;
        const label = bytes[offset];
        offset += 1;

        if (label === 0xf9 && offset + 5 <= bytes.length) {
          // Graphic Control Extension: blockSize(1), packed(1), delayLo(1), delayHi(1), transparent(1), term(1)
          const blockSize = bytes[offset];
          if (blockSize >= 4) {
            const delayCs = bytes[offset + 2] | (bytes[offset + 3] << 8);
            // Browsers treat 0 or 1 centisecond GIF delays as 100ms
            pendingDelayMs = delayCs <= 1 ? 100 : delayCs * 10;
          }
          offset += 1 + blockSize;
          // Consume terminator if present
          if (offset < bytes.length && bytes[offset] === 0) {
            offset += 1;
          }
        } else {
          skipSubBlocks();
        }
      } else if (introducer === 0x2c) {
        // Image Descriptor (9 bytes follow)
        if (offset + 9 > bytes.length) break;
        const imgPacked = bytes[offset + 8];
        offset += 9;

        if ((imgPacked & 0x80) !== 0) {
          const lctSize = 3 * (1 << ((imgPacked & 0x07) + 1));
          offset += lctSize;
        }

        // LZW Minimum Code Size byte + image data sub-blocks
        offset += 1;
        skipSubBlocks();

        frameCount += 1;
        totalMs += pendingDelayMs;
        pendingDelayMs = 100;
      } else {
        // Unexpected byte; bail cleanly
        break;
      }
    }

    if (frameCount <= 1 || totalMs <= 0) {
      return null;
    }

    return Math.min(MAX_GIF_DURATION_MS, Math.max(MIN_GIF_DURATION_MS, totalMs));
  } catch {
    return null;
  }
}

/**
 * Probe the duration (ms) of an uploaded MP4 blob via an offscreen <video> element.
 */
export function probeVideoDurationMs(blob) {
  return new Promise((resolve) => {
    if (typeof document === "undefined" || typeof URL === "undefined") {
      resolve(null);
      return;
    }

    const tempUrl = URL.createObjectURL(blob);
    const video = document.createElement("video");
    video.preload = "metadata";
    video.muted = true;

    let settled = false;
    const finish = (result) => {
      if (settled) return;
      settled = true;
      window.clearTimeout(timeoutId);
      video.onloadedmetadata = null;
      video.onerror = null;
      video.removeAttribute("src");
      video.load();
      URL.revokeObjectURL(tempUrl);
      resolve(result);
    };

    const timeoutId = window.setTimeout(() => finish(null), 2500);

    video.onloadedmetadata = () => {
      const sec = video.duration;
      if (typeof sec === "number" && Number.isFinite(sec) && sec > 0) {
        finish(Math.round(sec * 1000));
      } else {
        finish(null);
      }
    };

    video.onerror = () => finish(null);
    video.src = tempUrl;
  });
}

export async function loadAllCustomEmojis() {
  const db = await openDb();
  return new Promise((resolve, reject) => {
    const tx = db.transaction(STORE_NAME, "readonly");
    const store = tx.objectStore(STORE_NAME);
    const req = store.getAll();

    req.onsuccess = () => {
      const map = {};
      const rows = Array.isArray(req.result) ? req.result : [];
      for (const row of rows) {
        if (row && VIDEO_KEYS.includes(row.slotKey) && row.blob instanceof Blob) {
          map[row.slotKey] = row;
        }
      }
      resolve(map);
    };
    req.onerror = () => reject(req.error || new Error("Failed to read custom emojis."));
    tx.oncomplete = () => db.close();
  });
}

export async function saveCustomEmoji(slotKey, file) {
  if (!VIDEO_KEYS.includes(slotKey)) {
    throw new Error(`Unknown emoji slot: ${slotKey}`);
  }

  const check = validateEmojiFile(file);
  if (!check.valid) {
    throw new Error(check.error);
  }

  const durationMs =
    check.mediaType === "gif"
      ? await parseGifDurationMs(file)
      : await probeVideoDurationMs(file);

  const record = {
    slotKey,
    blob: file,
    mimeType: check.mimeType,
    mediaType: check.mediaType,
    fileName: check.fileName,
    sizeBytes: file.size,
    durationMs: durationMs || null,
    updatedAt: Date.now(),
  };

  const db = await openDb();
  await new Promise((resolve, reject) => {
    const tx = db.transaction(STORE_NAME, "readwrite");
    const store = tx.objectStore(STORE_NAME);
    const req = store.put(record);
    req.onsuccess = () => resolve();
    req.onerror = () => reject(req.error || new Error("Failed to save custom emoji."));
    tx.oncomplete = () => db.close();
  });

  return record;
}

export async function deleteCustomEmoji(slotKey) {
  const db = await openDb();
  await new Promise((resolve, reject) => {
    const tx = db.transaction(STORE_NAME, "readwrite");
    const store = tx.objectStore(STORE_NAME);
    const req = store.delete(slotKey);
    req.onsuccess = () => resolve();
    req.onerror = () => reject(req.error || new Error("Failed to reset custom emoji."));
    tx.oncomplete = () => db.close();
  });
}

export async function clearAllCustomEmojis() {
  const db = await openDb();
  await new Promise((resolve, reject) => {
    const tx = db.transaction(STORE_NAME, "readwrite");
    const store = tx.objectStore(STORE_NAME);
    const req = store.clear();
    req.onsuccess = () => resolve();
    req.onerror = () => reject(req.error || new Error("Failed to clear custom emojis."));
    tx.oncomplete = () => db.close();
  });
}
