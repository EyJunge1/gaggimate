package eu.gaggimate.mobile;

import okhttp3.Request;
import okhttp3.Response;
import okhttp3.WebSocket;
import okhttp3.WebSocketListener;

class MonitorSocket extends WebSocketListener {
    interface Scheduler {
        void postDelayed(Runnable task, long delayMs);
    }

    private final WebSocket.Factory client;
    private final Request request;
    private final Scheduler scheduler;
    private WebSocket socket;
    private long reconnectDelay = 1000;
    private boolean closed;

    MonitorSocket(WebSocket.Factory client, String host, Scheduler scheduler) {
        this.client = client;
        this.request = new Request.Builder().url("ws://" + host + "/ws").build();
        this.scheduler = scheduler;
    }

    synchronized void connect() {
        if (!closed && socket == null) socket = client.newWebSocket(request, this);
    }

    synchronized void close() {
        closed = true;
        if (socket != null) socket.close(1000, null);
    }

    @Override public synchronized void onOpen(WebSocket webSocket, Response response) {
        if (webSocket == socket) reconnectDelay = 1000;
    }

    @Override public void onClosing(WebSocket webSocket, int code, String reason) {
        // A peer may omit its status (1005), which is not a legal outgoing code.
        webSocket.close(1000, null);
    }

    @Override public void onClosed(WebSocket webSocket, int code, String reason) {
        scheduleReconnect(webSocket);
    }

    @Override public void onFailure(WebSocket webSocket, Throwable error, Response response) {
        scheduleReconnect(webSocket);
    }

    private synchronized void scheduleReconnect(WebSocket ended) {
        if (socket != ended) return;
        socket = null;
        if (closed) return;
        scheduler.postDelayed(this::connect, reconnectDelay);
        reconnectDelay = Math.min(reconnectDelay * 2, 30_000);
    }
}
