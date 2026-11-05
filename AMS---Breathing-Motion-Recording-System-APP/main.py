# server.py
from datetime import date, datetime
from fastapi import FastAPI, WebSocket, WebSocketDisconnect, Request, HTTPException
from fastapi.middleware.cors import CORSMiddleware
import struct
from typing import Dict, List, Optional
import json
import time
import os
import re

from telemetry_protocol import TelemetryProtocolError, decode_sample_batch

# -------------------- LOAD ENV --------------------
from dotenv import load_dotenv

ENV = os.getenv("ENV", "local")

if ENV == "prod":
    load_dotenv(".env.prod")
else:
    load_dotenv(".env.local")


app = FastAPI()

# CORS middleware - allow everything for local testing
app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"],
    allow_credentials=True,
    allow_methods=["*"],
    allow_headers=["*"],
)

# Store latest sensor data and connected clients
latest_sensor_data: Dict[str, dict] = {}
last_viewer_broadcast: Dict[str, float] = {}
# active_connections: device_id -> websocket
active_connections: Dict[str, WebSocket] = {}

class ConnectionManager:
    def __init__(self, connections: Dict[str, WebSocket]):
        self.active_connections = connections

    async def connect(self, websocket: WebSocket):
        # Accept incoming websocket
        await websocket.accept()

    def register_device(self, device_id: str, websocket: WebSocket):
        self.active_connections[device_id] = websocket
        print(f"✅ Registered: {device_id} (total connections: {len(self.active_connections)})")

    def disconnect(self, websocket: WebSocket):
        for device_id, ws in list(self.active_connections.items()):
            if ws == websocket:
                del self.active_connections[device_id]
                print(f"❌ Disconnected: {device_id} (remaining: {len(self.active_connections)})")
                break

    async def send_to_viewers(self, message: str) -> int:
        """
        Send message to all viewer connections (keys starting with 'viewer_').
        Removes any disconnected viewers automatically.
        """
        disconnected = []
        count_sent = 0
        # iterate a copy to be safe
        for client_id, ws in list(self.active_connections.items()):
            if client_id.startswith("viewer_"):
                try:
                    await ws.send_text(message)
                    count_sent += 1
                except Exception as e:
                    print(f"Error sending to viewer {client_id}: {e}")
                    disconnected.append(client_id)

        for d in disconnected:
            if d in self.active_connections:
                del self.active_connections[d]
                print(f"Removed disconnected viewer {d}")

        return count_sent

    async def send_to_devices(self, message: str) -> int:
        disconnected = []
        count_sent = 0
        for client_id, ws in list(self.active_connections.items()):
            if client_id.startswith("device_"):
                try:
                    await ws.send_text(message)
                    count_sent += 1
                except Exception as e:
                    print(f"Error sending to device {client_id}: {e}")
                    disconnected.append(client_id)
        for device_id in disconnected:
            self.active_connections.pop(device_id, None)
        return count_sent

manager = ConnectionManager(active_connections)

@app.websocket("/ws")
async def websocket_endpoint(websocket: WebSocket):
    """
    WebSocket endpoint used by React viewer(s).
    Expected first message from client: {"deviceId":"viewer"} (or any other id).
    After registration, we keep the socket open with a keep-alive loop (no blocking receive).
    Broadcasts are pushed from the /data POST handler.
    """
    await manager.connect(websocket)
    try:
        # Wait for the first message with an identification object
        initial_text = await websocket.receive_text()
        try:
            message = json.loads(initial_text)
        except Exception:
            # Not JSON - close
            await websocket.close(code=1003)
            return

        device_id = message.get("deviceId")
        if not device_id:
            await websocket.close(code=1003)
            return

        # assign a unique id for viewers
        if device_id == "viewer":
            import uuid
            device_id = f"viewer_{uuid.uuid4().hex[:8]}"

        manager.register_device(device_id, websocket)
        print(f"Connected WS: {device_id}")

        # Send existing latest data to new viewer (non-blocking)
        for sensor_id, sensor_data in latest_sensor_data.items():
            try:
                await websocket.send_text(json.dumps(sensor_data))
            except Exception:
                pass

        # Keep receiving browser control messages while sensor updates are
        # independently pushed by manager.send_to_viewers().
        while True:
            command_text = await websocket.receive_text()
            try:
                command = json.loads(command_text)
            except json.JSONDecodeError:
                continue
            if (command.get("type") != "command" or
                    command.get("command") not in {"start", "stop"}):
                continue
            outbound = {
                "type": "command",
                "command": command["command"],
                "allowDegraded": bool(command.get("allowDegraded", False)),
            }
            device_count = await manager.send_to_devices(
                json.dumps(outbound, separators=(",", ":"))
            )
            await websocket.send_text(json.dumps({
                "type": "commandQueued",
                "command": command["command"],
                "devices": device_count,
            }))

    except WebSocketDisconnect:
        manager.disconnect(websocket)
    except Exception as e:
        print(f"WebSocket error: {e}")
        manager.disconnect(websocket)

@app.websocket("/ws/device")
async def websocket_device_endpoint(websocket: WebSocket):
    """
    WebSocket endpoint for ESP32 devices to stream sensor data.
    Receives binary data: [channel_id (1 byte)] + [9 floats (36 bytes)] = 37 bytes
    """
    await websocket.accept()
    client_info = f"{websocket.client.host}:{websocket.client.port}"
    print(f"[WS] ESP32 device connected: {client_info}")

    # Store device info from handshake
    module_id = "ESP32-BNO055"
    mac = "unknown"
    try:
        while True:
            # Receive data from ESP32
            data = await websocket.receive()

            # Handle text messages (handshake)
            if 'text' in data:
                text_data = data['text']
                try:
                    json_data = json.loads(text_data)
                    if json_data.get('type') == 'handshake':
                        module_id = json_data.get('module', 'ESP32-BNO055')
                        mac = json_data.get('mac', 'unknown')
                        print(f"[WS] Handshake from {module_id}, MAC: {mac}")
                        manager.register_device(f"device_{mac}", websocket)
                        # Send acknowledgment
                        await websocket.send_text(json.dumps({
                            "type": "ack",
                            "status": "connected",
                            "timestamp": int(time.time() * 1000)
                        }))
                    elif json_data.get('type') in {'controllerStatus', 'commandResult'}:
                        json_data['moduleId'] = module_id
                        json_data['mac'] = mac
                        await manager.send_to_viewers(json.dumps(json_data))
                except json.JSONDecodeError:
                    pass

            # Handle binary messages (sensor data)
            elif 'bytes' in data:
                binary_data = data['bytes']

                if binary_data.startswith(b"BTWS"):
                    try:
                        batch = decode_sample_batch(binary_data)
                        newest_by_sensor = {}
                        for sensor_data in batch["samples"]:
                            sensor_data["moduleId"] = module_id
                            sensor_data["mac"] = mac
                            device_key = f"{module_id}_{sensor_data['globalSensorId']}_{mac}"
                            latest_sensor_data[device_key] = sensor_data
                            newest_by_sensor[device_key] = sensor_data

                        now_monotonic = time.monotonic()
                        for device_key, sensor_data in newest_by_sensor.items():
                            if now_monotonic - last_viewer_broadcast.get(device_key, 0.0) >= 0.05:
                                last_viewer_broadcast[device_key] = now_monotonic
                                await manager.send_to_viewers(json.dumps(sensor_data))
                    except TelemetryProtocolError as e:
                        print(f"⚠️ Invalid BreathTrack telemetry: {e}")
                    continue

                # Parse: [channel(1 byte)] + [9 floats(36 bytes)] = 37 bytes
                if len(binary_data) == 37:
                    channel_id = binary_data[0]  # First byte is channel/sensor ID

                    try:
                        values = struct.unpack("<9f", binary_data[1:37])
                        accel = [float(values[0]), float(values[1]), float(values[2])]
                        gyro  = [float(values[3]), float(values[4]), float(values[5])]
                        mag   = [float(values[6]), float(values[7]), float(values[8])]
                        timestamp_ms = int(time.time() * 1000)

                        sensor_data = {
                            "moduleId": module_id,
                            "sensorId": str(channel_id),
                            "mac": mac,
                            "accel": accel,
                            "gyro": gyro,
                            "mag": mag,
                            "timestamp": timestamp_ms
                        }

                        device_key = f"{module_id}_{channel_id}_{mac}"
                        latest_sensor_data[device_key] = sensor_data

                        print(f"[WS] Data from {device_key}: Accel={accel}, Gyro={gyro}, Mag={mag}")

                        # Broadcast to viewers (reuse existing manager)
                        try:
                            await manager.send_to_viewers(json.dumps(sensor_data))
                        except Exception as e:
                            print(f"❌ Error broadcasting: {e}")

                    except struct.error as e:
                        print(f"❌ Failed to unpack binary data: {e}")
                else:
                    print(f"⚠️ Unexpected binary length: {len(binary_data)} bytes")

    except WebSocketDisconnect:
        print(f"[-] ESP32 device disconnected: {client_info}")
    except Exception as e:
        print(f"[ERROR] Device WebSocket error: {e}")
    finally:
        manager.disconnect(websocket)

@app.post("/data")
async def receive_binary(request: Request):
    """
    Receive binary POSTs from Arduino (9 floats, 36 bytes).
    Headers expected:
      - Module-ID
      - Sensor-ID
      - MAC-Address

    Broadcasts to viewers via WebSocket.
    """
    try:
        module_id = request.headers.get("Module-ID", "unknown")
        sensor_id = request.headers.get("Sensor-ID", "unknown")
        mac = request.headers.get("MAC-Address", "unknown")

        print(f"📨 Received HTTP data from {module_id}_{sensor_id}_{mac}")

        body = await request.body()
        if len(body) < 36:
            print(f"❌ Invalid payload size: {len(body)} bytes (expected at least 36)")
            return {"status": "error", "msg": "Invalid payload size"}

        try:
            values = struct.unpack("<9f", body[:36])
        except struct.error as e:
            print(f"❌ Struct unpack error: {e}")
            return {"status": "error", "msg": "Struct unpack failed"}

        accel = [float(values[0]), float(values[1]), float(values[2])]
        gyro  = [float(values[3]), float(values[4]), float(values[5])]
        mag   = [float(values[6]), float(values[7]), float(values[8])]
        timestamp_ms = int(time.time() * 1000)

        sensor_data = {
            "moduleId": module_id,
            "sensorId": sensor_id,
            "mac": mac,
            "accel": accel,
            "gyro": gyro,
            "mag": mag,
            "timestamp": timestamp_ms
        }

        device_key = f"{module_id}_{sensor_id}_{mac}"
        latest_sensor_data[device_key] = sensor_data

        print(f"📊 Processed data from {device_key}")
        print(f"    Accel: {accel}")
        print(f"    Gyro:  {gyro}")
        print(f"    Mag:   {mag}")

        # Forward to viewers (non-blocking)
        try:
            await manager.send_to_viewers(json.dumps(sensor_data))
        except Exception as e:
            print(f"❌ Error broadcasting to viewers: {e}")

        return {"status": "ok", "received_at": time.time(), "saved": False}
    except Exception as e:
        print(f"❌ Error processing HTTP data: {e}")
        return {"status": "error", "msg": str(e)}


# ----------------------- ✅ Database Setup -----------------------
from sqlalchemy import (
    create_engine, Column, Integer, Float, String,
    Date, ForeignKey, func, text
)
from sqlalchemy.engine import URL
from sqlalchemy.orm import relationship, sessionmaker
from sqlalchemy.ext.declarative import declarative_base
from sqlalchemy.exc import SQLAlchemyError
from passlib.context import CryptContext
from pydantic import BaseModel, field_validator

DB_USER = os.getenv("DB_USER")
DB_PASSWORD = os.getenv("DB_PASSWORD")
DB_HOST = os.getenv("DB_HOST")
DB_PORT = os.getenv("DB_PORT", "5432")
DB_NAME = os.getenv("DB_NAME")
DB_SCHEMA = os.getenv("DB_SCHEMA", "public").strip()

if not all([DB_USER, DB_PASSWORD, DB_HOST, DB_NAME]):
    raise RuntimeError("❌ Database environment variables not set")

if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", DB_SCHEMA):
    raise RuntimeError("❌ DB_SCHEMA must be a valid PostgreSQL identifier")

DATABASE_URL = URL.create(
    drivername="postgresql+psycopg2",
    username=DB_USER,
    password=DB_PASSWORD,
    host=DB_HOST,
    port=int(DB_PORT),
    database=DB_NAME,
)

engine = create_engine(DATABASE_URL, pool_pre_ping=True)
SessionLocal = sessionmaker(bind=engine)
Base = declarative_base()

if DB_SCHEMA.lower() != "public":
    try:
        with engine.begin() as connection:
            connection.execute(text(f'CREATE SCHEMA IF NOT EXISTS "{DB_SCHEMA}"'))
    except SQLAlchemyError as e:
        print(f"⚠️ Database schema initialization skipped: {e}")

pwd_context = CryptContext(schemes=["bcrypt"], deprecated="auto")
 
# -------------------- UTIL --------------------

def calculate_age(dob):
    if isinstance(dob, str):
        dob = datetime.strptime(dob, "%Y-%m-%d").date()
    today = date.today()
    return today.year - dob.year - ((today.month, today.day) < (dob.month, dob.day))

def hash_password(p):
    # Bcrypt has a 72-byte limit; truncate to be safe
    p_truncated = p[:72] if isinstance(p, str) else str(p)[:72]
    return pwd_context.hash(p_truncated)

def verify(p, h):
    # Truncate password to 72 bytes for bcrypt compatibility
    p_truncated = p[:72] if isinstance(p, str) else str(p)[:72]
    return pwd_context.verify(p_truncated, h)

# -------------------- TABLES (UNCHANGED) --------------------

class PatientInfo(Base):
    __tablename__ = "patientInfo"
    __table_args__ = {"schema": DB_SCHEMA}

    id = Column(Integer, primary_key=True, index=True)
    patient_id = Column(Integer, unique=True, nullable=False, index=True)

    weight = Column(Float)
    height = Column(Float)
    waist_circumference = Column(Float)
    chest_circumference = Column(Float)
    gender = Column(String(20))
    dob = Column(Date)
    password = Column(String(255))

    records = relationship("RecordedInfo", back_populates="patient")


class RecordedInfo(Base):
    __tablename__ = "RecordedInfo"
    __table_args__ = {"schema": DB_SCHEMA}

    id = Column(Integer, primary_key=True, index=True)
    patient_id = Column(
        Integer,
        ForeignKey(f"{DB_SCHEMA}.patientInfo.patient_id"),
        nullable=False
    )

    test_id = Column(Integer, nullable=False)

    weight = Column(Float)
    height = Column(Float)
    waist_circumference = Column(Float)
    chest_circumference = Column(Float)
    gender = Column(String(20))
    age = Column(Integer)

    moduleID = Column(String(50))
    sensorID = Column(String(50))
    dataType = Column(String(20))
    timestamp = Column(String(30))
    elapsedTime = Column(String(30))

    accelX = Column(Float)
    accelY = Column(Float)
    accelZ = Column(Float)
    gyroX = Column(Float)
    gyroY = Column(Float)
    gyroZ = Column(Float)
    magX = Column(Float)
    magY = Column(Float)
    magZ = Column(Float)

    value = Column(Float)
    spirometerValue = Column(Float)

    patient = relationship("PatientInfo", back_populates="records")

try:
    Base.metadata.create_all(bind=engine)
except SQLAlchemyError as e:
    print(f"⚠️ Database table initialization skipped: {e}")

# -------------------- SCHEMAS (UNCHANGED) --------------------

class RegisterSchema(BaseModel):
    PatientId: int
    Weight: float
    Height: float
    Waist_circumference: float
    Chest_circumference: float
    gender: str
    dob: str
    password: str

    @field_validator('password')
    def validate_password(cls, v):
        if len(v) > 72:
            raise ValueError('Password must not exceed 72 characters (bcrypt limit)')
        if len(v) < 6:
            raise ValueError('Password must be at least 6 characters')
        return v

class LoginSchema(BaseModel):
    PatientId: int
    Password: str

    @field_validator('Password')
    def validate_password(cls, v):
        if len(v) > 72:
            raise ValueError('Password must not exceed 72 characters')
        return v

class UpdateSchema(BaseModel):
    PatientId: int
    Weight: float
    Height: float
    Waist_circumference: float
    Chest_circumference: float
    gender: str

class RecordedInfoSchema(BaseModel):
    patient_id: int
    test_id: int
    weight: float
    height: float
    waist_circumference: float
    chest_circumference: float
    gender: str

    moduleID: str | None = None
    sensorID: str | None = None
    dataType: str | None = None
    timestamp: int | None = None
    elapsedTime: int | None = None

    accelX: float | None = None
    accelY: float | None = None
    accelZ: float | None = None
    gyroX: float | None = None
    gyroY: float | None = None
    gyroZ: float | None = None
    magX: float | None = None
    magY: float | None = None
    magZ: float | None = None

    value: float | None = None
    spirometerValue: float | None = None

# -------------------- ENDPOINTS (UNCHANGED) --------------------

@app.post("/register")
def register(data: RegisterSchema):
    db = SessionLocal()
    try:
        if db.query(PatientInfo).filter(PatientInfo.patient_id == data.PatientId).first():
            raise HTTPException(409, "Patient already exists")

        patient = PatientInfo(
            patient_id=data.PatientId,
            weight=data.Weight,
            height=data.Height,
            waist_circumference=data.Waist_circumference,
            chest_circumference=data.Chest_circumference,
            gender=data.gender,
            dob=datetime.strptime(data.dob, "%Y-%m-%d").date(),
            password=hash_password(data.password)
        )

        db.add(patient)
        db.commit()
        return {"status": "success"}

    except HTTPException:
        raise
    except SQLAlchemyError as e:
        db.rollback()
        print(f"❌ Database error in /register: {e}")
        raise HTTPException(503, "Database unavailable")

    finally:
        db.close()

@app.post("/login")
def login(data: LoginSchema):
    db = SessionLocal()
    try:
        user = db.query(PatientInfo).filter(
            PatientInfo.patient_id == data.PatientId
        ).first()

        if not user or not verify(data.Password, user.password):
            raise HTTPException(401, "Invalid credentials")

        return {"status": "success", "PatientId": user.patient_id}

    except HTTPException:
        raise
    except SQLAlchemyError as e:
        print(f"❌ Database error in /login: {e}")
        raise HTTPException(503, "Database unavailable")

    finally:
        db.close()

@app.put("/update-patient")
def update_patient(data: UpdateSchema):
    db = SessionLocal()
    try:
        user = db.query(PatientInfo).filter(
            PatientInfo.patient_id == data.PatientId
        ).first()

        if not user:
            raise HTTPException(404, "User not found")

        user.weight = data.Weight
        user.height = data.Height
        user.waist_circumference = data.Waist_circumference
        user.chest_circumference = data.Chest_circumference
        user.gender = data.gender

        db.commit()
        return {"status": "success"}

    except HTTPException:
        raise
    except SQLAlchemyError as e:
        db.rollback()
        print(f"❌ Database error in /update-patient: {e}")
        raise HTTPException(503, "Database unavailable")

    finally:
        db.close()

@app.get("/get-patient/{patient_id}")
def get_patient(patient_id: int):
    db = SessionLocal()
    try:
        patient = db.query(PatientInfo).filter(
            PatientInfo.patient_id == patient_id
        ).first()

        if not patient:
            raise HTTPException(404, "Patient not found")

        return {
            "PatientId": patient.patient_id,
            "Weight": patient.weight,
            "Height": patient.height,
            "Waist_circumference": patient.waist_circumference,
            "Chest_circumference": patient.chest_circumference,
            "gender": patient.gender,
            "dob": patient.dob,
            "age": calculate_age(patient.dob)
        }

    except HTTPException:
        raise
    except SQLAlchemyError as e:
        print(f"❌ Database error in /get-patient: {e}")
        raise HTTPException(503, "Database unavailable")

    finally:
        db.close()

@app.post("/recorded-data")
def save_data(rows: List[RecordedInfoSchema]):
    db = SessionLocal()
    saved = 0

    try:
        if not rows:
            print("❌ /recorded-data: No data submitted")
            raise HTTPException(400, "No recording data submitted")

        print(f"📥 /recorded-data received {len(rows)} rows")

        has_sensor_rows = any((row.dataType or "").lower() == "sensor" for row in rows)
        has_spirometer_rows = any((row.dataType or "").lower() == "spirometer" for row in rows)

        print(f"   Sensor rows: {sum(1 for row in rows if (row.dataType or '').lower() == 'sensor')}")
        print(f"   Spirometer rows: {sum(1 for row in rows if (row.dataType or '').lower() == 'spirometer')}")

        if not has_sensor_rows or not has_spirometer_rows:
            error_msg = "Invalid recording: both sensor and spirometer readings are required for a valid final result"
            print(f"❌ /recorded-data validation failed: {error_msg}")
            raise HTTPException(
                400,
                error_msg
            )

        for row in rows:
            patient = db.query(PatientInfo).filter(
                PatientInfo.patient_id == row.patient_id
            ).first()
            if not patient:
                print(f"⚠️ Patient {row.patient_id} not found in database - skipping")
                continue

            try:
                rec = RecordedInfo(**row.model_dump(), age=calculate_age(patient.dob))
                db.add(rec)
                saved += 1
            except Exception as e:
                print(f"❌ Error creating RecordedInfo row: {e}")
                continue

        db.commit()
        print(f"✅ Successfully saved {saved} rows to database")
        return {"status": "ok", "stored": saved}

    except HTTPException:
        db.rollback()
        raise
    except SQLAlchemyError as e:
        db.rollback()
        print(f"❌ Database error in /recorded-data: {e}")
        print(f"   Error type: {type(e).__name__}")
        raise HTTPException(503, f"Database unavailable: {str(e)}")
    except Exception as e:
        db.rollback()
        print(f"❌ Unexpected error in /recorded-data: {e}")
        raise HTTPException(500, f"Internal error: {str(e)}")
    finally:
        db.close()

@app.get("/next-test-id/{patient_id}")
def get_next_test_id(patient_id: int):
    db = SessionLocal()
    try:
        last_test = (
            db.query(func.max(RecordedInfo.test_id))
            .filter(RecordedInfo.patient_id == patient_id)
            .scalar()
        )

        return {"nextTestId": 1 if last_test is None else last_test + 1}

    except SQLAlchemyError as e:
        print(f"❌ Database error in /next-test-id: {e}")
        raise HTTPException(503, "Database unavailable")

    finally:
        db.close()

# -------------------- HEALTH CHECK --------------------
@app.get("/health")
def health_check():
    """Check backend health and database connectivity"""
    db = SessionLocal()
    try:
        # Test database connection
        db.query(PatientInfo).first()
        db_status = "✅ Connected"
        db_ok = True
    except Exception as e:
        db_status = f"❌ Failed: {str(e)}"
        db_ok = False
    finally:
        db.close()

    return {
        "status": "healthy" if db_ok else "unhealthy",
        "database": db_status,
        "env": ENV,
        "db_host": DB_HOST,
        "db_name": DB_NAME,
        "ws_connections": len(active_connections),
        "timestamp": int(time.time() * 1000)
    }
