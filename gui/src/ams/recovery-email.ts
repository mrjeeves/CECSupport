// Only create an unsent message locally. No address, password or unencrypted
// recovery material is handed to a mail client, network endpoint or mailto URI.
export async function recoveryAttachment(file: string, owner: boolean, password: string) {
  if (password.trim().length < 16 || /^\d+$/.test(password.trim())) {
    throw Error("Use a separate passphrase of at least 16 characters.");
  }
  const { ZipWriter, BlobWriter, TextReader } = await import("@zip.js/zip.js");
  const writer = new ZipWriter(new BlobWriter("application/zip"), { useWebWorkers: false });
  await writer.add(owner ? "AMS-owner-recovery.json" : "AMS-recovery.json", new TextReader(file), {
    password, encryptionStrength: 3, zipCrypto: false, level: 0,
  });
  return writer.close();
}

export async function recoveryDraft(archive: Blob) {
  const encoded = btoa(String.fromCharCode(...new Uint8Array(await archive.arrayBuffer())));
  const boundary = "CriticalSupport-" + crypto.randomUUID();
  const text = [
    "X-Unsent: 1",
    "Subject: My encrypted recovery backup",
    "MIME-Version: 1.0",
    'Content-Type: multipart/mixed; boundary="' + boundary + '"', "",
    "--" + boundary,
    "Content-Type: text/plain; charset=us-ascii", "",
    "Private recovery backup for Critical Support. Keep your passphrase separately.",
    "Use an AES-compatible ZIP app to extract the JSON file before recovery.", "",
    "--" + boundary,
    'Content-Type: application/zip; name="recovery.zip"',
    'Content-Disposition: attachment; filename="recovery.zip"',
    "Content-Transfer-Encoding: base64", "",
    ...encoded.match(/.{1,76}/g) ?? [],
    "--" + boundary + "--", "",
  ].join("\r\n");
  return new Blob([text], { type: "message/rfc822" });
}
