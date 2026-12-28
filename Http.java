package com.ziran.modules;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.ByteBuffer;
import java.nio.CharBuffer;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.CodingErrorAction;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.security.MessageDigest;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import java.util.HashMap;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.Future;
import java.util.concurrent.ScheduledFuture;
import java.util.concurrent.ScheduledThreadPoolExecutor;
import java.util.concurrent.ThreadFactory;
import java.util.concurrent.ThreadPoolExecutor;
import java.util.concurrent.TimeUnit;
import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLContext;
import javax.net.ssl.TrustManager;
import javax.net.ssl.TrustManagerFactory;
import javax.net.ssl.X509TrustManager;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** HTTP host. Requests enter through the C protocol validator. */
public final class Http {
    private static final int PART_BYTES = 32768;
    private static final int MAX_BYTES_RESERVED = 67108896;
    private static final String HEX = "0123456789abcdef";
    private static final ThreadFactory THREADS = task -> {
        Thread thread = new Thread(task, "ziran-http");
        thread.setDaemon(true);
        return thread;
    };
    private static final class Transfer {
        Future<?> task;
        ScheduledFuture<?> timer;
        volatile HttpURLConnection connection;
        JSONObject result;
        byte[] bytes;
        int cursor;
        int reservation;
        boolean ready;
    }
    private final HashMap<Integer, Transfer> transfers = new HashMap<>();
    private final ThreadPoolExecutor workers = new ThreadPoolExecutor(
        8, 8, 30, TimeUnit.SECONDS, new ArrayBlockingQueue<Runnable>(8), THREADS);
    private final ScheduledThreadPoolExecutor timers =
        new ScheduledThreadPoolExecutor(1, THREADS);
    private int next;
    public Http(android.content.Context application) {
        workers.allowCoreThreadTimeOut(true);
        timers.setRemoveOnCancelPolicy(true);
    }
    private static JSONObject state(String name) {
        JSONObject result = new JSONObject();
        try {
            result.put("state", name);
        } catch (Exception impossible) {
            throw new IllegalStateException(impossible);
        }
        return result;
    }
    private static JSONObject error(String name) {
        JSONObject result = state("error");
        try {
            result.put("error", name);
        } catch (Exception impossible) {
            throw new IllegalStateException(impossible);
        }
        return result;
    }
    private synchronized void complete(Transfer t, JSONObject result) {
        if (t.result == null)
            t.result = result;
        if (t.timer != null)
            t.timer.cancel(false);
        notifyAll();
    }
    private synchronized void completeBytes(Transfer t, int status, byte[] bytes)
        throws JSONException {
        if (t.result == null) {
            JSONObject result =
                state("bytes").put("status", status).put("length", bytes.length);
            t.bytes = bytes;
            complete(t, result);
        }
    }
    private synchronized void completeBinary(
        Transfer t, int status, byte[] bytes, JSONArray headers) throws JSONException {
        if (t.result == null) {
            char[] encoded = new char[bytes.length * 2];
            for (int i = 0; i < bytes.length; i++) {
                int value = bytes[i] & 255;
                encoded[i * 2] = HEX.charAt(value >>> 4);
                encoded[i * 2 + 1] = HEX.charAt(value & 15);
            }
            JSONObject result = state("done")
                                    .put("status", status)
                                    .put("body", new String(encoded))
                                    .put("headers", headers);
            complete(t, result);
        }
    }
    private static byte[] decodeHex(String hex) {
        if (hex.length() > 2 * 33554448 || hex.length() % 2 != 0)
            throw new IllegalArgumentException("body");
        byte[] out = new byte[hex.length() / 2];
        for (int i = 0; i < out.length; i++) {
            int high = Character.digit(hex.charAt(2 * i), 16);
            int low = Character.digit(hex.charAt(2 * i + 1), 16);
            if (high < 0 || low < 0)
                throw new IllegalArgumentException("body");
            out[i] = (byte) (high * 16 + low);
        }
        return out;
    }
    private String readBytes(int id, Transfer t) throws JSONException {
        if (!t.ready)
            return error("not_ready").toString();
        int end = Math.min(t.bytes.length, t.cursor + PART_BYTES);
        char[] encoded = new char[(end - t.cursor) * 2];
        for (int i = t.cursor, at = 0; i < end; i++) {
            int value = t.bytes[i] & 255;
            encoded[at++] = HEX.charAt(value >>> 4);
            encoded[at++] = HEX.charAt(value & 15);
        }
        boolean last = end == t.bytes.length;
        String result = state("chunk")
                            .put("body", new String(encoded))
                            .put("last", last)
                            .toString();
        t.cursor = end;
        if (last)
            transfers.remove(id);
        return result;
    }
    private void stop(Transfer t) {
        if (t.timer != null)
            t.timer.cancel(false);
        if (t.task != null)
            t.task.cancel(true);
        HttpURLConnection connection = t.connection;
        if (connection != null)
            connection.disconnect();
        workers.purge();
    }
    public synchronized String call(String request) {
        try {
            JSONObject q = new JSONObject(request);
            String op = q.getString("op");
            boolean key = op.equals("deviceKey");
            boolean pinned = op.equals("executePinned") || op.equals("executeDevice");
            if (pinned != q.has("spkiSha256")
                || ((pinned || key) && !q.getString("url").startsWith("https://"))
                || (pinned && !q.getString("spkiSha256").matches("[0-9a-f]{64}")))
                return error("request").toString();
            if (pinned || key || op.equals("start") || op.equals("startBytes")
                || op.equals("execute") || op.equals("executeBinary")) {
                int requested = op.equals("startBytes") ? q.getInt("maxBytes") : 0;
                int reserved = 0;
                for (Transfer active : transfers.values())
                    reserved += active.reservation;
                if (transfers.size() >= 8 || next == Integer.MAX_VALUE
                    || requested > MAX_BYTES_RESERVED - reserved)
                    return error("capacity").toString();
                int id = ++next;
                Transfer t = new Transfer();
                t.reservation = requested;
                transfers.put(id, t);
                try {
                    t.timer = timers.schedule(() -> {
                        complete(t, error("timeout"));
                        stop(t);
                    }, q.getInt("timeout"), TimeUnit.MILLISECONDS);
                    t.task = workers.submit(() -> {
                        if (key)
                            readKey(q, t);
                        else
                            transfer(q, t);
                    });
                } catch (RuntimeException failure) {
                    stop(t);
                    transfers.remove(id);
                    return error("capacity").toString();
                }
                if (pinned || key || op.equals("execute")
                    || op.equals("executeBinary")) {
                    try {
                        while (t.result == null) {
                            wait();
                        }
                        return t.result.toString();
                    } catch (InterruptedException interrupted) {
                        Thread.currentThread().interrupt();
                        stop(t);
                        return error("cancelled").toString();
                    } finally {
                        transfers.remove(id);
                    }
                }
                return state("started").put("id", id).toString();
            }
            int id = q.getInt("id");
            Transfer t = transfers.get(id);
            if (t == null)
                return error("unknown").toString();
            if (op.equals("cancel")) {
                transfers.remove(id);
                complete(t, error("cancelled"));
                stop(t);
                return state("cancelled").toString();
            }
            if (op.equals("readBytes"))
                return readBytes(id, t);
            if (!op.equals("poll"))
                return error("request").toString();
            if (t.result == null)
                return state("pending").toString();
            if (t.bytes == null)
                transfers.remove(id);
            else
                t.ready = true;
            return t.result.toString();
        } catch (Exception failure) {
            return error("request").toString();
        }
    }
    /** The whole file, or null when it cannot be read or is too large. */
    private static byte[] readFile(String path) {
        java.io.File file = new java.io.File(path);
        long length = file.length();
        if (length > 33554448)
            return null;
        byte[] bytes = new byte[(int) length];
        try (java.io.DataInputStream input =
                 new java.io.DataInputStream(new java.io.FileInputStream(file))) {
            input.readFully(bytes);
            return input.read() == -1 ? bytes : null;
        } catch (java.io.IOException unreadable) {
            return null;
        }
    }
    // Each pinned request gets its own TLS session cache. Keep the platform
    // certificate checks and HttpsURLConnection's default hostname verification.
    private static void pinServer(HttpsURLConnection connection, String hex)
        throws java.security.GeneralSecurityException {
        TrustManagerFactory factory =
            TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
        factory.init((KeyStore) null);
        X509TrustManager platform = (X509TrustManager) factory.getTrustManagers()[0];
        byte[] expected = decodeHex(hex);
        MessageDigest sha256 = MessageDigest.getInstance("SHA-256");
        X509TrustManager pinned = new X509TrustManager() {
            public X509Certificate[] getAcceptedIssuers() {
                return platform.getAcceptedIssuers();
            }
            public void checkClientTrusted(X509Certificate[] chain, String auth)
                throws CertificateException {
                platform.checkClientTrusted(chain, auth);
            }
            public void checkServerTrusted(X509Certificate[] chain, String auth)
                throws CertificateException {
                platform.checkServerTrusted(chain, auth);
                byte[] actual = sha256.digest(chain[0].getPublicKey().getEncoded());
                if (!MessageDigest.isEqual(expected, actual)) {
                    throw new CertificateException("Server key mismatch");
                }
            }
        };
        SSLContext tls = SSLContext.getInstance("TLS");
        tls.init(null, new TrustManager[] {pinned}, null);
        connection.setSSLSocketFactory(tls.getSocketFactory());
    }
    /**
     * Local devices sign their own certificates. Keep the leaf certificate, and
     * when a key is expected accept only a certificate holding exactly that key.
     */
    private static X509Certificate[] trustDevice(HttpsURLConnection connection,
        String hex) throws java.security.GeneralSecurityException {
        byte[] expected = hex == null ? null : decodeHex(hex);
        X509Certificate[] leaf = new X509Certificate[1];
        X509TrustManager device = new X509TrustManager() {
            public X509Certificate[] getAcceptedIssuers() {
                return new X509Certificate[0];
            }
            public void checkClientTrusted(X509Certificate[] chain, String auth)
                throws CertificateException {
                throw new CertificateException("Not a server");
            }
            public void checkServerTrusted(X509Certificate[] chain, String auth)
                throws CertificateException {
                leaf[0] = chain[0];
                if (expected == null)
                    return;
                try {
                    byte[] actual = MessageDigest.getInstance("SHA-256").digest(
                        chain[0].getPublicKey().getEncoded());
                    if (MessageDigest.isEqual(expected, actual))
                        return;
                } catch (java.security.NoSuchAlgorithmException missing) {
                    throw new CertificateException(missing);
                }
                throw new CertificateException("Server key mismatch");
            }
        };
        SSLContext tls = SSLContext.getInstance("TLS");
        tls.init(null, new TrustManager[] {device}, null);
        connection.setSSLSocketFactory(tls.getSocketFactory());
        // The certificate check above decides which peer may answer.
        connection.setHostnameVerifier((host, session) -> true);
        return leaf;
    }
    /**
     * Complete a TLS handshake and return the peer's public key, sending no request.
     */
    private void readKey(JSONObject q, Transfer t) {
        HttpsURLConnection connection = null;
        try {
            connection = (HttpsURLConnection) new URL(q.getString("url"))
                             .openConnection(java.net.Proxy.NO_PROXY);
            X509Certificate[] leaf = trustDevice(connection, null);
            t.connection = connection;
            connection.setConnectTimeout(q.getInt("timeout"));
            connection.setReadTimeout(q.getInt("timeout"));
            connection.connect();
            byte[] key = leaf[0].getPublicKey().getEncoded();
            StringBuilder encoded = new StringBuilder(key.length * 2);
            for (byte value : key)
                encoded.append(HEX.charAt((value & 255) >>> 4))
                    .append(HEX.charAt(value & 15));
            complete(t, state("key").put("spki", encoded.toString()));
        } catch (java.net.SocketTimeoutException failure) {
            complete(t, error("timeout"));
        } catch (Exception failure) {
            complete(t, error("network"));
        } finally {
            if (connection != null)
                connection.disconnect();
            t.connection = null;
        }
    }
    private void transfer(JSONObject q, Transfer t) {
        HttpURLConnection connection = null;
        try {
            boolean device = q.getString("op").equals("executeDevice");
            boolean pinned = device || q.getString("op").equals("executePinned");
            connection = (HttpURLConnection) (pinned || q.optBoolean("localOnly", false)
                    ? new URL(q.getString("url"))
                          .openConnection(java.net.Proxy.NO_PROXY)
                    : new URL(q.getString("url")).openConnection());
            if (device) {
                trustDevice((HttpsURLConnection) connection, q.getString("spkiSha256"));
            } else if (pinned) {
                pinServer((HttpsURLConnection) connection, q.getString("spkiSha256"));
            }
            t.connection = connection;
            if (Thread.currentThread().isInterrupted())
                return;
            connection.setInstanceFollowRedirects(false);
            connection.setConnectTimeout(q.getInt("timeout"));
            connection.setReadTimeout(q.getInt("timeout"));
            connection.setUseCaches(false);
            String method = q.getString("method");
            String op = q.getString("op");
            connection.setRequestMethod(method);
            JSONArray headers = q.getJSONArray("headers");
            for (int i = 0; i < headers.length(); i++) {
                JSONObject h = headers.getJSONObject(i);
                connection.addRequestProperty(
                    h.getString("name"), h.getString("value"));
            }
            if (!method.equals("GET") && !method.equals("HEAD")) {
                byte[] body;
                if (pinned || op.equals("executeBinary"))
                    body = decodeHex(q.getString("body"));
                else if (q.has("bodyFile")) {
                    body = readFile(q.getString("bodyFile"));
                    if (body == null) {
                        complete(t, error("file"));
                        return;
                    }
                } else {
                    ByteBuffer encoded =
                        StandardCharsets.UTF_8.newEncoder()
                            .onMalformedInput(CodingErrorAction.REPLACE)
                            .replaceWith(
                                new byte[] {(byte) 0xef, (byte) 0xbf, (byte) 0xbd})
                            .encode(CharBuffer.wrap(q.getString("body")));
                    body = new byte[encoded.remaining()];
                    encoded.get(body);
                }
                connection.setDoOutput(true);
                connection.setFixedLengthStreamingMode(body.length);
                try (OutputStream output = connection.getOutputStream()) {
                    output.write(body);
                }
            }
            int status = connection.getResponseCode();
            if (status < 200 || status > 599) {
                complete(t, error("network"));
                return;
            }
            InputStream source = status == 204 || method.equals("HEAD") ? null
                : status >= 400 ? connection.getErrorStream()
                                : connection.getInputStream();
            ByteArrayOutputStream body = new ByteArrayOutputStream();
            int max = q.getInt("maxBytes");
            if (source != null)
                try (InputStream input = source) {
                    byte[] buffer = new byte[8192];
                    int n;
                    while ((n = input.read(buffer)) != -1) {
                        if (n > max - body.size()) {
                            complete(t, error("size"));
                            return;
                        }
                        body.write(buffer, 0, n);
                    }
                }
            byte[] received = body.toByteArray();
            if (q.getString("op").equals("startBytes")) {
                completeBytes(t, status, received);
                return;
            }
            if (pinned || op.equals("executeBinary")) {
                completeBinary(t, status, received, responseHeaders(connection));
                return;
            }
            String text;
            try {
                text = StandardCharsets.UTF_8.newDecoder()
                           .onMalformedInput(CodingErrorAction.REPORT)
                           .onUnmappableCharacter(CodingErrorAction.REPORT)
                           .decode(ByteBuffer.wrap(received))
                           .toString();
            } catch (CharacterCodingException malformed) {
                complete(t, error("utf8"));
                return;
            }
            JSONObject done = state("done").put("status", status).put("body", text);
            JSONArray responseHeaders = responseHeaders(connection);
            done.put("headers", responseHeaders);
            String etag = connection.getHeaderField("ETag");
            if (entityTag(etag))
                done.put("etag", etag);
            complete(t, done);
        } catch (java.net.SocketTimeoutException failure) {
            complete(t, error("timeout"));
        } catch (Exception failure) {
            complete(t, error("network"));
        } finally {
            if (connection != null)
                connection.disconnect();
            t.connection = null;
        }
    }
    public synchronized void close() {
        for (Transfer t : transfers.values()) {
            complete(t, error("cancelled"));
            stop(t);
        }
        transfers.clear();
        workers.shutdownNow();
        timers.shutdownNow();
    }

    private static boolean entityTag(String tag) {
        if (tag == null || tag.isEmpty() || tag.length() > 256)
            return false;
        for (int i = 0; i < tag.length(); i++) {
            char c = tag.charAt(i);
            if (c < 33 || c > 126)
                return false;
        }
        return true;
    }

    private static JSONArray responseHeaders(HttpURLConnection connection)
        throws JSONException {
        JSONArray headers = new JSONArray();
        for (int i = 0;; i++) {
            String name = connection.getHeaderFieldKey(i);
            String value = connection.getHeaderField(i);
            if (name == null && value == null) {
                break;
            }
            // Skip the status line. Indexed access keeps repeated fields.
            if (name != null && value != null) {
                headers.put(new JSONObject().put("name", name).put("value", value));
            }
        }
        return headers;
    }
}
