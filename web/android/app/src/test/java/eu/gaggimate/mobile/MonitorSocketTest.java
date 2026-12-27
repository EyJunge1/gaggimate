package eu.gaggimate.mobile;

import static org.junit.Assert.*;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;
import okhttp3.*;
import okhttp3.mockwebserver.MockResponse;
import okhttp3.mockwebserver.MockWebServer;
import org.junit.Test;

public class MonitorSocketTest {
    @Test public void remoteCloseIsAcknowledgedAndReconnectsOnlyOnce() throws Exception {
        OkHttpClient client = new OkHttpClient();
        try (MockWebServer server = new MockWebServer()) {
            LinkedBlockingQueue<Integer> replies = new LinkedBlockingQueue<>();
            LinkedBlockingQueue<Runnable> retries = new LinkedBlockingQueue<>();
            LinkedBlockingQueue<WebSocket> opened = new LinkedBlockingQueue<>();
            server.enqueue(new MockResponse().withWebSocketUpgrade(new WebSocketListener() {
                @Override public void onOpen(WebSocket socket, Response response) {
                    socket.close(1000, "restart");
                }
                @Override public void onClosed(WebSocket socket, int code, String reason) {
                    replies.add(code);
                }
            }));
            server.enqueue(new MockResponse().withWebSocketUpgrade(new WebSocketListener() {
                @Override public void onClosing(WebSocket socket, int code, String reason) {
                    socket.close(1000, null);
                }
            }));
            MonitorSocket monitor = new MonitorSocket(client, "localhost:" + server.getPort(),
                    (task, delay) -> retries.add(task)) {
                @Override public void onOpen(WebSocket socket, Response response) {
                    super.onOpen(socket, response);
                    opened.add(socket);
                }
            };
            monitor.connect();
            WebSocket first = opened.poll(5, TimeUnit.SECONDS);
            assertEquals(Integer.valueOf(1000), replies.poll(5, TimeUnit.SECONDS));
            Runnable retry = retries.poll(5, TimeUnit.SECONDS);
            assertNotNull(retry);
            retry.run();
            assertNotNull(opened.poll(5, TimeUnit.SECONDS));
            monitor.onFailure(first, new Exception(), null);
            monitor.close();
            assertNull(retries.poll(300, TimeUnit.MILLISECONDS));
            assertEquals(2, server.getRequestCount());
        } finally {
            client.dispatcher().executorService().shutdownNow();
            client.connectionPool().evictAll();
        }
    }
}
