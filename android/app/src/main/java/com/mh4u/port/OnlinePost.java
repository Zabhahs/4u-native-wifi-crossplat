package com.mh4u.port;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.URL;
import java.nio.charset.StandardCharsets;

import javax.net.ssl.HttpsURLConnection;

/**
 * The online login's HTTPS request (the native side: app_native/https_android.cpp, through GameActivity.onlinePost). The
 * TLS is the system's: the server's certificate is checked against the system's store and its name against the address.
 * Nothing here logs what is sent or received: it is the player's console identity.
 */
final class OnlinePost {
    private static final int TIMEOUT_MS = 10000, MAX_ANSWER = 64 << 10;

    private OnlinePost() {
    }

    /**
     * Blocks. headers: "Name: value" lines. The HTTP status, a line's end and the answer's body; or "0", a line's end and
     * why there was no answer.
     */
    static byte[] post(String url, String headers, byte[] body) {
        HttpsURLConnection c = null;
        try {
            c = (HttpsURLConnection) new URL(url).openConnection();
            c.setConnectTimeout(TIMEOUT_MS);
            c.setReadTimeout(TIMEOUT_MS);
            c.setInstanceFollowRedirects(false);  // (the identity goes to the address the player gave and nowhere else)
            c.setUseCaches(false);
            c.setRequestMethod("POST");
            for (String line : headers.split("\n")) {
                int colon = line.indexOf(": ");
                if (colon > 0) c.setRequestProperty(line.substring(0, colon), line.substring(colon + 2));
            }
            c.setDoOutput(true);
            c.setFixedLengthStreamingMode(body.length);
            try (OutputStream out = c.getOutputStream()) {
                out.write(body);
            }
            int status = c.getResponseCode();
            ByteArrayOutputStream answer = new ByteArrayOutputStream();
            answer.write((status + "\n").getBytes(StandardCharsets.US_ASCII));
            long end = System.nanoTime() + 15_000_000_000L;  // (a server that sends a byte at a time)
            try (InputStream in = status >= 400 ? c.getErrorStream() : c.getInputStream()) {
                byte[] part = new byte[4096];
                for (int n; in != null && (n = in.read(part)) >= 0; ) {
                    answer.write(part, 0, n);
                    if (answer.size() > MAX_ANSWER || System.nanoTime() - end > 0) throw new IOException("the answer is too long");
                }
            }
            return answer.toByteArray();
        } catch (Exception e) {
            return ("0\n" + e.getClass().getSimpleName()).getBytes(StandardCharsets.US_ASCII);
        } finally {
            if (c != null) c.disconnect();
        }
    }
}
