# Lista de tareas pendientes – tp-2025-2c-RoundRobin101 (Iteración 2)

## 1. Resumen general
- **Estado actual:** Iteración 1 completada (conexiones iniciales entre módulos).  
- **Objetivos principales de la iteración:**  
  - Completar Query Control.  
  - Implementar planificación FIFO en Master con soporte de múltiples conexiones.  
  - Implementar Worker con ejecución completa de Queries e intérprete de instrucciones.  
  - Inicializar estructura básica de Storage con operaciones simuladas.  

---

## 2. Módulos y pendientes

### Módulo: QUERY CONTROL
- **Responsable(s):**  
- **Estado general:** [En progreso]  
- **Tareas pendientes:**
  - [ ] Implementar conexión estable al Master con envío de path de Query y prioridad – **Alta** – 25/09 – Responsable:  
  - [ ] Lectura y parseo de archivo Query antes de envío – **Alta** – 27/09 – Responsable:  
  - [ ] Logs mínimos obligatorios (conexión, envío de Query, lectura, finalización) – **Media** – 30/09 – Responsable:  

---

### Módulo: MASTER
- **Responsable(s):**  
- **Estado general:** [En progreso]  
- **Tareas pendientes:**
  - [ ] Aceptar múltiples conexiones simultáneas de Query Control – **Alta** – 28/09 – Responsable:  
  - [ ] Aceptar múltiples conexiones de Workers – **Alta** – 01/10 – Responsable:  
  - [ ] Planificación bajo FIFO (colas READY/EXEC) – **Alta** – 05/10 – Responsable:  
  - [ ] Envío y recepción de mensajes con Workers y reenvío a Query Control – **Alta** – 07/10 – Responsable:  
  - [ ] Logs mínimos obligatorios (conexión/desconexión de Query Control y Workers, envío/recepción de Query) – **Media** – 08/10 – Responsable:  

---

### Módulo: WORKER
- **Responsable(s):**  
- **Estado general:** [En progreso]  
- **Tareas pendientes:**
  - [ ] Lectura de archivo de Query desde path configurado – **Alta** – 27/09 – Responsable:  
  - [ ] Implementación del Query Interpreter (CREATE, TRUNCATE, WRITE, READ, TAG, COMMIT, FLUSH, DELETE, END) – **Alta** – 03/10 – Responsable:  
  - [ ] Creación y gestión de tablas de páginas – **Alta** – 06/10 – Responsable:  
  - [ ] Conexión y registro ante Master y Storage – **Alta** – 05/10 – Responsable:  
  - [ ] Logs mínimos obligatorios (recepción Query, fetch instrucción, instrucción realizada, etc.) – **Media** – 08/10 – Responsable:  

---

### Módulo: STORAGE
- **Responsable(s):**  
- **Estado general:** [En progreso]  
- **Tareas pendientes:**
  - [ ] Implementar inicialización bajo `FRESH_START` – **Alta** – 29/09 – Responsable:  
  - [ ] Crear estructura de directorios (`superblock.config`, `bitmap.bin`, `blocks_hash_index.config`, `/physical_blocks`, `/files`) – **Alta** – 02/10 – Responsable:  
  - [ ] Mock de operaciones (CREATE, READ, WRITE, TRUNCATE, etc.) con valores fijos definidos – **Alta** – 06/10 – Responsable:  
  - [ ] Logs mínimos obligatorios (File creado, truncado, commit, bloque escrito/leído, etc.) – **Media** – 08/10 – Responsable:  

---

## 3. Dependencias entre módulos
- Worker depende de Storage para handshake y parámetros (tamaño de bloque).  
- Worker depende de Master para recibir Queries.  
- Master depende de Query Control para iniciar ejecución.  

---

## 4. Riesgos / Problemas detectados
- Riesgo de retraso si no se integran a tiempo los mocks de Storage.  
- Complejidad en Query Interpreter por la cantidad de instrucciones.  

---

## 5. Próximos pasos
- Integración de todos los módulos en entorno distribuido antes del 10/10.  
- Testing de planificación FIFO con múltiples Query Control y Workers conectados.  
- Verificación de logs mínimos en todos los módulos.  
