import json
import asyncio
import uvicorn
from fastapi import FastAPI, WebSocket, WebSocketDisconnect
import paho.mqtt.client as mqtt

app = FastAPI(title="Edge AI Air Quality Backend")

# --- CẤU HÌNH MQTT ---
# Sử dụng public broker để test nhanh, khi nào có server riêng thì đổi IP sau
MQTT_BROKER = "mqtt-dashboard.com" 
MQTT_PORT = 1883
MQTT_TOPIC = "ra6m5/sensor/data"

# --- QUẢN LÝ WEBSOCKET (Cho Front-end) ---
class ConnectionManager:
    def __init__(self):
        self.active_connections: list[WebSocket] = []

    async def connect(self, websocket: WebSocket):
        await websocket.accept()
        self.active_connections.append(websocket)

    def disconnect(self, websocket: WebSocket):
        self.active_connections.remove(websocket)

    async def broadcast(self, message: str):
        for connection in self.active_connections:
            await connection.send_text(message)

manager = ConnectionManager()
loop = None

# --- CALLBACKS MQTT (Nhận từ ESP32) ---
def on_connect(client, userdata, flags, rc):
    print(f"[MQTT] Đã kết nối tới Broker {MQTT_BROKER} với mã lỗi: {rc}")
    client.subscribe(MQTT_TOPIC)
    print(f"[MQTT] Đã subscribe vào topic: {MQTT_TOPIC}")

def on_message(client, userdata, msg):
    payload = msg.payload.decode("utf-8")
    print(f"[MQTT] Nhận dữ liệu: {payload}")
    
    # Đẩy dữ liệu qua WebSockets cho Front-end
    if loop is not None and manager.active_connections:
        asyncio.run_coroutine_threadsafe(manager.broadcast(payload), loop)

mqtt_client = mqtt.Client()
mqtt_client.on_connect = on_connect
mqtt_client.on_message = on_message

# --- LIFESPAN SERVER ---
@app.on_event("startup")
async def startup_event():
    global loop
    loop = asyncio.get_running_loop()
    # Khởi chạy vòng lặp MQTT dưới background thread
    mqtt_client.connect(MQTT_BROKER, MQTT_PORT, 60)
    mqtt_client.loop_start() 

@app.on_event("shutdown")
async def shutdown_event():
    mqtt_client.loop_stop()
    mqtt_client.disconnect()

# --- ENDPOINT WEBSOCKET ---
@app.websocket("/ws")
async def websocket_endpoint(websocket: WebSocket):
    await manager.connect(websocket)
    try:
        while True:
            # Chờ nhận dữ liệu từ Web (nếu có)
            data = await websocket.receive_text()
            print(f"[WebSocket] Nhận từ Front-end: {data}")
    except Exception as e: 
        # Bắt luôn Exception chung để mọi thể loại đứt kết nối (F5, tắt tab...) đều không làm sập Server
        manager.disconnect(websocket)
        print("[WebSocket] Front-end đã ngắt kết nối an toàn.")

if __name__ == "__main__":
    uvicorn.run(app, host="0.0.0.0", port=8000)