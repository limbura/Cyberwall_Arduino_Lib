// Методы для устройств, осуществляющие работу с БД MySQL

#ifndef CyberwallMySQL_h
#define CyberwallMySQL_h

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// ОТЛАДОЧНАЯ ИНФОРМАЦИЯ //
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

// Детальность отладочной информации по работе с БД MySQL которая выводится в Serial
// Эти макросы должны быть объявлены ДО ПОДКЛЮЧЕНИЯ БИБЛИОТЕКИ ESP32_MySQL иначе не будут работать
#define 			ESP32_MYSQL_DEBUG_PORT	Serial
#define 			_ESP32_MYSQL_LOGLEVEL_  0       				// Debug Level from 0 to 4

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// БИБЛИОТЕКИ //
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

#include <Arduino.h>
#include <SimpleSerialPrint.h>
#include <ESP32_MySQL_Eres.h>					// MySQL - локальный форк т.к. в библиотеки делал правки

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// КЛАСС //
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

class CyberwallMySQL
{
	public:
		// Конфигурация БД - имя БД, таблиц и столбцов
		struct DbConfig {
			const char* const DB_NAME;			// Название БД
			const char* const TABLE_BALANCE;	// Название таблицы баланса
			const char* const COL_CARD_ID;		// Название колонки в БД card id
			const char* const COL_ID;			// Название колонки в БД ID
			const char* const COL_MONEY;		// Название колонки в БД Деньги
			const char* const COL_LOSA;			// Название колонки в БД Соц рейтинг
			const char* const COL_NAME;			// Название колонки в БД Имя пользователя

			// Необязательные поля только для замков
			const char* const TABLE_LOCKS = nullptr;		// Название таблицы списка замков
			const char* const COL_OPEN_CMD = nullptr;		// Название колонки команды открытия в таблице замков
			const char* const COL_LOCK_ID = nullptr;		// Название колонки id замка в таблице замков
		};

		// Коды ошибок, возвращаемых методами
		enum class Error : uint8_t {
			NO_ERROR				= 0,		// Метод выполнен успешно
			USER_NOT_FOUND			= 1,		// Пользователя (или отправителя платежа) с указанным cardId нет в БД
			RECEIVER_NOT_FOUND		= 2,		// Пользователя получателя платежа с указанным cardId нет в БД
			ZERO_DENY				= 3,		// Недостаточно средств. Исполнение приведет к снижению баланса ниже нуля - операция не выполнена
			RECEIVER_OVERFLOW		= 4,		// Переполнение INT32 в БД. Исполнение приведет к выход значения за пределы переменной - операция не выполнена
			NOT_CONNECTED			= 5,		// Ошибка при подключении к БД
			QUERY_ERROR				= 6,    	// Ошибка при выполнении запроса к БД (БД вернула Error в ответ на запрос, подробнее в логах при высоком уровне дебага MySQL библиотеки)
			INCORRECT_DATA			= 7,		// Формат полученных от БД данных отличается от ожидаемого
			LOCK_NOT_FOUND			= 8,		// Замок с таким lockId не найден в БД
			ACCESS_ALREADY_GRANTED	= 9,		// Указанный пользователь уже имеет право открывать указанный замок
			ACCESS_ALREADY_REVOKED	= 10		// Указанный пользователь итак не имеет права открывать указанный замок
		};

	private:

		// Объект для работы с MySQL
		ESP32_MySQL_Connection connection;

		// Параметры подключения
		const IPAddress IP;
		const uint16_t PORT;
		char* const USER;
		char* const PASSW;

		// Структура и имена полей БД
		const DbConfig DB_CONFIG;

		// Периодические попытки переподключения при неудаче
		bool connFailReported = false;					// Информация о неудаче при подключении была выведена в Serial
		const uint32_t RECONNECT_INTERVAL_MS;			// Интервал между попытками, мс
		uint32_t lastConnectAttemptMs = 0;         		// Время последней попытки
		bool connectionAttempted = false;          		// Была ли хоть одна попытка

		//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Служебная функция фактически повторяющая clear_ok_packet из библиотеки, потому что в библиотеке она private
		// Нужна чтобы очистить OK_PACKET который MySQL присылает после выполнения процедур через CALL чтобы недочитанный пакет не оставался в буфере и не ломал последующие запросы
		bool clearProcedureResult(ESP32_MySQL_Connection& connection) {
			int _num;
			do {
				_num = connection.client->available();
				if (_num > 0) {
					if (!connection.read_packet() ||
						connection.packet_len <= 0 ||
						connection.packet_len > MAX_TRANSMISSION_UNIT) {
						return false;
					}
					if (connection.get_packet_type() != ESP32_MYSQL_OK_PACKET) {
						connection.parse_error_packet();
						return false;
					}
				}
			} while (_num > 0);
			return true;
		}

	public:
	
		//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Конструктор
		CyberwallMySQL(
			Client& networkClient,
			const IPAddress& ip, 
			const uint16_t& port, 
			char* user, 
			char* passw, 
			const DbConfig& config,
			const uint32_t& reconnectInterval
		) : 
			connection(&networkClient),
			IP(ip),
			PORT(port),
			USER(user),
			PASSW(passw),
			DB_CONFIG(config),
			RECONNECT_INTERVAL_MS(reconnectInterval) {
		}

		//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Выводит в Serial код ошибки CyberwallMySQLError
		static void printErrCode(Error errCode) {
			switch (errCode)
			{
			case Error::NO_ERROR:
				ESP32_MYSQL_DISPLAY("CyberwallMySQLError: NO_ERROR: Нет ошибок, успешное выполнение.");
				break;
			case Error::USER_NOT_FOUND:
				ESP32_MYSQL_DISPLAY("CyberwallMySQLError: USER_NOT_FOUND: Пользователя (или отправителя платежа) с указанным cardId нет в БД.");
				break;
			case Error::RECEIVER_NOT_FOUND:
				ESP32_MYSQL_DISPLAY("CyberwallMySQLError: RECEIVER_NOT_FOUND: Пользователя получателя платежа с указанным cardId нет в БД.");
				break;
			case Error::ZERO_DENY:
				ESP32_MYSQL_DISPLAY("CyberwallMySQLError: ZERO_DENY: Недостаточно средств. Исполнение приведет к снижению баланса ниже нуля - операция не выполнена.");
				break;
			case Error::RECEIVER_OVERFLOW:
				ESP32_MYSQL_DISPLAY("CyberwallMySQLError: RECEIVER_OVERFLOW: Переполнение INT32 в БД. Исполнение приведет к выход значения за пределы переменной - операция не выполнена.");
				break;
			case Error::NOT_CONNECTED:
				ESP32_MYSQL_DISPLAY("CyberwallMySQLError: NOT_CONNECTED: Ошибка при подключении к БД.");
				break;
			case Error::QUERY_ERROR:
				ESP32_MYSQL_DISPLAY("CyberwallMySQLError: QUERY_ERROR: Ошибка при выполнении запроса к БД (БД вернула Error в ответ на запрос, подробнее в логах при высоком уровне дебага MySQL библиотеки).");
				break;
			case Error::INCORRECT_DATA:
				ESP32_MYSQL_DISPLAY("CyberwallMySQLError: INCORRECT_DATA: Формат полученных от БД данных отличается от ожидаемого.");
				break;
			case Error::LOCK_NOT_FOUND:
				ESP32_MYSQL_DISPLAY("CyberwallMySQLError: LOCK_NOT_FOUND: Замка с указанным lockId нет в БД.");
				break;
			case Error::ACCESS_ALREADY_GRANTED:
				ESP32_MYSQL_DISPLAY("CyberwallMySQLError: ACCESS_ALREADY_GRANTED: Указанный пользователь уже имеет право открывать указанный замок.");
				break;
			case Error::ACCESS_ALREADY_REVOKED:
				ESP32_MYSQL_DISPLAY("CyberwallMySQLError: ACCESS_ALREADY_REVOKED: Указанный пользователь итак не имеет права открывать указанный замок.");
				break;
			default:
				ESP32_MYSQL_DISPLAY("CyberwallMySQLError: Неизвестный код ошибки.");;
			}
		}

		//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Есть ли сейчас соединение с БД
		bool isConnected() {
			return connection.connected();
		}

		//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Открыть и поддерживать соединение с БД. Вызывать каждый цикл. isNetworkConnect = WiFi / Ethernet подключен
		void processing(bool isNetworkConnect) {
			
			if (!isNetworkConnect) {
				// WiFi / Ethernet не подключен
				connection.close();
				connectionAttempted = false;
				connFailReported = false;
				return;
			}

			if (connection.connected()) {
				// Соединение уже установлено
				connFailReported = false;
				return;
			}

			// Соединения нет - проверить интервал между попытками
			uint32_t _now = millis();

			if (connectionAttempted &&
				(uint32_t)(_now - lastConnectAttemptMs) < RECONNECT_INTERVAL_MS) {
				// С прошлой попытки прошло недостаточно времени
				return;
			}

			// Начать попытку подключения
			lastConnectAttemptMs = _now;
			connectionAttempted = true;

			if (connection.connectNonBlocking(IP, PORT, USER, PASSW) == RESULT_OK) {
				// Соединение установлено
				PRINTL("mysqlProcessing: соединение с БД установлено.");
				connFailReported = false;
			}
			else {
				// Не удалось подключиться
				if (!connFailReported) {
					PRINTL("mysqlProcessing: не удалось подключиться к БД.");
					connFailReported = true;
				}
				connection.close();
			}
		}

		//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Получает текущее время сервера MySQL в формате unix timestamp и записывает его в time
		Error getTime(uint32_t& time) {

			ESP32_MySQL_Query _mysqlQueryMem(&connection);    	        	// Создать экземпляр query
			Error _errCode = Error::NO_ERROR;   							// Инициализация возвращаемого кода ошибки функции
			time = 0;                                                   	// Инициализация возвращаемого значения

			// Составить строку запроса
			String _request = String("SELECT UNIX_TIMESTAMP();");

			// Вывод запроса в Serial
			ESP32_MYSQL_DISPLAY1("mysqlGetTime: отправка запроса: ",_request);

			// Выполнить запрос
			if (_mysqlQueryMem.execute(_request.c_str())) {
				// Успешное выполнение запроса
				// Прочитать в ответе колонки и строки
				column_names *_cols = _mysqlQueryMem.get_columns();
				row_values *_rows = _mysqlQueryMem.get_next_row();
				if (_rows != NULL) {
					// Данные есть
					char* _strTime = _rows->values[0];
					// Проверка допустимости значения
					if (_strTime == nullptr || _strTime[0] == '\0') {
						// Значение пустое
						ESP32_MYSQL_DISPLAY("mysqlGetTime: БД вернула пустое значение.");
						_errCode = Error::INCORRECT_DATA;
					}
					else {
						// Значение не пустое
						char* _endPtr;
						unsigned long _time = strtoul(_strTime, &_endPtr, 10);    // Конвертация в unsigned long, в endPtr попадает место где остановился
						if (*_endPtr != '\0') {
							// Значение не является числом
							ESP32_MYSQL_DISPLAY1("mysqlGetTime: БД вернула значение, не являющееся числом: ",_strTime);
							_errCode = Error::INCORRECT_DATA;
						}
						else {
							// Значение является числом
							time = (uint32_t)_time;
							ESP32_MYSQL_DISPLAY1("mysqlGetTime: чтение успешно: ",time);
							_errCode = Error::NO_ERROR;
						}
					}
					// Дочитать результат SELECT до конца чтобы данные не остались в буфере и не вышли в начале следующего запроса
					uint32_t _dataCounter = 0;
					while (_mysqlQueryMem.get_next_row() != NULL) {
						// Вызывать get_next_row пока она не вернет NULL 
						_dataCounter++;
					}
					if (_dataCounter > 0) {
						ESP32_MYSQL_DISPLAY("mysqlGetTime: в ответ на запрос пришло слишком много данных.");
					}
				}
				else {
					// Данных нет
					ESP32_MYSQL_DISPLAY("mysqlGetTime: в ответе нет значения.");
					_errCode = Error::INCORRECT_DATA;
				}
			}
			else {
				// Ошибка при выполнении запроса
				ESP32_MYSQL_DISPLAY("mysqlGetTime: ошибка выполнения запроса SELECT (ошибка _mysqlQueryMem.execute), код ош. см. debug сообщения ESP32_MySQL.");
				_errCode = Error::QUERY_ERROR;
			}

			return _errCode;
		}

		//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Читает баланс пользователя и его имя по указанному cardId и возвращает в balance и name
		// Если sourceLosa = true, читает losa, иначе money
		Error readBalanceAndName(uint64_t cardId, bool sourceLosa, int32_t& balance, String& name) {

			ESP32_MySQL_Query _mysqlQueryMem(&connection);    	        	// Создать экземпляр query
			Error _errCode = Error::NO_ERROR;   							// Инициализация возвращаемого кода ошибки функции
			balance = 0;                                                	// Инициализация возвращаемого значения
			name = "";                                                  	// Инициализация возвращаемого значения

			// Определить читать деньги или соц рейтинг
			const char* _colBalance;
			if (sourceLosa)
				_colBalance = DB_CONFIG.COL_LOSA;
			else
				_colBalance = DB_CONFIG.COL_MONEY;

			// Составить строку запроса
			String _request = String("SELECT ") + _colBalance + ", " + DB_CONFIG.COL_NAME + 
						+ " FROM " + DB_CONFIG.DB_NAME + "." + DB_CONFIG.TABLE_BALANCE 
						+ " WHERE " + DB_CONFIG.COL_CARD_ID + " = '" + cardId + "';";

			// Вывод запроса в Serial
			ESP32_MYSQL_DISPLAY1("mysqlReadBalanceAndName: отправка запроса: ",_request);

			// Выполнить запрос
			if (_mysqlQueryMem.execute(_request.c_str())) {
				// Успешное выполнение запроса
				// Прочитать в ответе колонки и строки
				column_names *_cols = _mysqlQueryMem.get_columns();
				row_values *_rows = _mysqlQueryMem.get_next_row();
				if (_rows != NULL) {
					// Данные есть
					char* _strBalance = _rows->values[0];		// Первая колонка - баланс
					char* _strName = _rows->values[1];			// Вторая колонка - имя
					// Проверка значения баланса
					if (_strBalance == nullptr || _strBalance[0] == '\0') {
						// Значение баланса пустое
						ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: БД вернула пустое значение баланса.");
						_errCode = Error::NO_ERROR;
					}
					else {
						// Значение баланса не пустое
						char* _endPtr;
						int64_t _int64value = strtoll(_strBalance, &_endPtr, 10);    // Конвертация в long, в endPtr попадает место где остановился
						if (*_endPtr != '\0') {
							// Значение баланса не является числом
							ESP32_MYSQL_DISPLAY1("mysqlReadBalanceAndName: БД вернула значение баланса, не являющееся числом: ",_strBalance);
							_errCode = Error::NO_ERROR;
						}
						else {
							// Значение баланса является числом, проверка что оно влезает в int32
							if (_int64value < INT32_MIN || _int64value > INT32_MAX) {
								// Значение вне диапазона
								ESP32_MYSQL_DISPLAY1("mysqlReadBalanceAndName: БД вернула баланс вне диапазона int32: ",_strBalance);
								_errCode = Error::NO_ERROR;
							}
							else {
								// Значение баланса в диапазоне
								balance = (int32_t)_int64value;
								// Проверка значения имени
								if (_strName == nullptr) {
									// Значение имени пустое
									ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: БД вернула NULL вместо имени.");
									_errCode = Error::NO_ERROR;
								}
								else {
									// Значение имени не пустое
									if (_strName[0] == '\0') {
										// Имя не заполнено (пустая строка)
										ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: поле имени не заполнено.");
										_errCode = Error::NO_ERROR;
									}
									else {
										name = String(_strName);
									}
									// Все проверки завершены, чтение успешно
									ESP32_MYSQL_DISPLAY3("mysqlReadBalanceAndName: чтение успешно: ", name, " , ", balance);
									_errCode = Error::NO_ERROR;
								}
							}
						}
					}
					// Дочитать результат SELECT до конца чтобы данные не остались в буфере и не вышли в начале следующего запроса
					uint32_t _dataCounter = 0;
					while (_mysqlQueryMem.get_next_row() != NULL) {
						// Вызывать get_next_row пока она не вернет NULL 
						_dataCounter++;
					}
					if (_dataCounter > 0) {
						ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: в ответ на SELECT пришло слишком много данных, проверь код процедуры, БД, уникальность card_id!");
					}
				}
				else {
					// Данных нет
					ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: в ответе нет значения / SELECT не нашел ни одной строки.");
					_errCode = Error::USER_NOT_FOUND;
				}
			}
			else {
				// Ошибка при выполнении запроса
				ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: ошибка выполнения запроса SELECT (ошибка _mysqlQueryMem.execute), код ош. см. debug сообщения ESP32_MySQL.");
				_errCode = Error::QUERY_ERROR;
			}

			return _errCode;
		}

		//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Переводит amount баланса от пользователя с sorceCardId пользователю с receiverCardId
		// Если sourceLosa = true, влияет на losa, иначе на money. Amount должно быть положительным. Если в результате баланс отправителя должен стать отрицательным, не выполняет перевод
		Error transferBalance(uint64_t senderCardId, uint64_t receiverCardId, uint32_t amount, bool sourceLosa) {

			ESP32_MySQL_Query _mysqlQueryMem(&connection);    	        	// Создать экземпляр query
			Error _errCode = Error::NO_ERROR;   							// Инициализация возвращаемого кода ошибки функции

			// Составить запрос
			String _request = String("CALL ") + DB_CONFIG.DB_NAME + ".transferBalanceTerminal(" + senderCardId + ", " + receiverCardId + ", " + amount + ", " + sourceLosa + ");";

			// Вывод запроса в Serial
			ESP32_MYSQL_DISPLAY1("mysqlTransferBalance: отправка запроса: ",_request);

			// Выполнить запрос
			if ( _mysqlQueryMem.execute(_request.c_str()) ) {
				// Успешное выполнение запроса
				// Проверить возвращаемый процедурой errCode
				column_names *_cols = _mysqlQueryMem.get_columns();
				row_values *_rows = _mysqlQueryMem.get_next_row();
				if (_rows != NULL) {
					// Данные есть
					char* _strErrCodeFromMySql = _rows->values[0];
					// Проверка допустимости значения
					if (_strErrCodeFromMySql == nullptr || _strErrCodeFromMySql[0] == '\0') {
						// Значение пустое
						ESP32_MYSQL_DISPLAY("mysqlTransferBalance: процедура выполнена успешно, но вернула пустое значение.");
						_errCode = Error::NO_ERROR;
					}
					else {
						// Значение не пустое
						char* _endPtr;
						long _errCodeFromMySql = strtol(_strErrCodeFromMySql, &_endPtr, 10);    // Конвертация в uint8, в endPtr попадает место где остановился
						if (*_endPtr != '\0') {
							// Значение не является числом
							ESP32_MYSQL_DISPLAY1("mysqlTransferBalance: процедура выполнена успешно, но вернула не цифровое значение: ",_strErrCodeFromMySql);
							_errCode = Error::NO_ERROR;
						}
						else {
							// Значение является числом
							PRINTL("mysqlTransferBalance: процедура выполнена успешно.");
							_errCode = (Error)_errCodeFromMySql;
						}
					}
					// Дочитать полученные данные до конца чтобы данные не остались в буфере и не вышли в начале следующего запроса
					uint32_t _dataCounter = 0;
					while (_mysqlQueryMem.get_next_row() != NULL) {
						// Вызывать get_next_row пока она не вернет NULL 
						_dataCounter++;
					}
					if (_dataCounter > 0) {
						ESP32_MYSQL_DISPLAY("mysqlTransferBalance: в ответ на запрос пришло слишком много данных, проверь код процедуры, уникальность card_id!");
						_errCode = Error::NO_ERROR;
					}
				}
				else {
					// Данных нет
					ESP32_MYSQL_DISPLAY("mysqlTransferBalance: процедура выполнена успешно, но ничего не вернула.");
					_errCode = Error::NO_ERROR;
				}
				// Очистить служебные OK-пакеты после CALL
				_mysqlQueryMem.clear_ok_packet();
			}
			else {
				// Ошибка при выполнении запроса
				ESP32_MYSQL_DISPLAY("mysqlTransferBalance: ошибка выполнения процедуры (ошибка _mysqlQueryMem.execute), код ош. см. debug сообщения ESP32_MySQL.");
				_errCode = Error::QUERY_ERROR;
			}

			return _errCode;

		}

		//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Проверяет есть ли у cardId право открывать замок lockId
		// Возвращает код ошибки вызова процедуры, право доступа возвращается в accessGranted
		Error checkLockAccess(uint32_t lockId, uint64_t cardId, bool& accessGranted) {

			ESP32_MySQL_Query _mysqlQueryMem(&connection);    	        	// Создать экземпляр query
			Error _errCode = Error::NO_ERROR;   							// Инициализация возвращаемого кода ошибки функции
			accessGranted = false;

			// Составить запрос
			String _request = String("CALL ") + DB_CONFIG.DB_NAME + ".checkLockAccess(" + lockId + ", " + cardId + ");";

			// Вывод запроса в Serial
			ESP32_MYSQL_DISPLAY1("mysqlCheckLockAccess: отправка запроса: ",_request);

			// Выполнить запрос
			if ( _mysqlQueryMem.execute(_request.c_str()) ) {
				// Успешное выполнение запроса
				// Получить столбцы и первую строку ответа БД
				column_names *_cols = _mysqlQueryMem.get_columns();
				row_values *_rows = _mysqlQueryMem.get_next_row();
				if (_rows != nullptr) {
					// Данные есть
					if (_cols->num_fields == 2 &&
						_cols != nullptr &&
						_rows->values[0] != nullptr &&
						_rows->values[1] != nullptr) {
							// В ответе от БД содержится 2 столбца
							// Получить значения
							char* _strAccessGranted = _rows->values[0];
							char* _strErrCodeFromMySql = _rows->values[1];
							// Проверить accessGranted
							if (strcmp(_strAccessGranted, "0") == 0 || 
								strcmp(_strAccessGranted, "1") == 0 ) {
								// Значение accessGranted допустимое - 0 или 1
								// Проверка _errCode
								char* _endPtr;
								long _errCodeFromMySql = strtol(_strErrCodeFromMySql, &_endPtr, 10);    // Конвертация в long, в endPtr попадает место где остановился
								if (*_endPtr != '\0' || _endPtr == _strErrCodeFromMySql) {
									// Значение не является числом или пустое
									ESP32_MYSQL_DISPLAY1("mysqlCheckLockAccess: процедура выполнена успешно, но вернула в errCode не цифровое значение: ", _strErrCodeFromMySql);
									_errCode = Error::INCORRECT_DATA;
								}
								else {
									// Значение является числом
									_errCode = (Error)_errCodeFromMySql;
									if (_errCode != Error::NO_ERROR) {
										// Если errCode не 0 принудительно установить accessGranted = false
										accessGranted = false;
									}
									else {
										accessGranted = (strcmp(_strAccessGranted, "1") == 0);
									}
									PRINTL2("mysqlCheckLockAccess: процедура выполнена успешно, accessGranted: ", accessGranted);
								}
							}
							else {
								PRINTL2("mysqlCheckLockAccess: процедура выполнена успешно, но вернула в accessGranted недопустимое значение: ", _strAccessGranted);
								_errCode = Error::INCORRECT_DATA;
							}

					}
					else {
						PRINTL("mysqlCheckLockAccess: в ответ на запрос пришло неверное количество столбцов, либо одно или оба значения отсутствуют.");
						_errCode = Error::INCORRECT_DATA;
					}
					// Дочитать полученные данные до конца чтобы данные не остались в буфере и не вышли в начале следующего запроса
					uint32_t _dataCounter = 0;
					while (_mysqlQueryMem.get_next_row() != NULL) {
						// Вызывать get_next_row пока она не вернет NULL 
						_dataCounter++;
					}
					if (_dataCounter > 0) {
						ESP32_MYSQL_DISPLAY("mysqlCheckLockAccess: в ответ на запрос пришло слишком много данных, проверь код процедуры, БД, уникальность card_id и lock_id!");
						_errCode = Error::INCORRECT_DATA;
						accessGranted = false;
					}
				}
				else {
					// Данных нет
					ESP32_MYSQL_DISPLAY("mysqlCheckLockAccess: процедура выполнена успешно, но ничего не вернула.");
					_errCode = Error::INCORRECT_DATA;
				}
				// Очистить служебные OK-пакеты после CALL
				_mysqlQueryMem.clear_ok_packet();
			}
			else {
				// Ошибка при выполнении запроса
				ESP32_MYSQL_DISPLAY("mysqlCheckLockAccess: ошибка выполнения процедуры (ошибка _mysqlQueryMem.execute), код ош. см. debug сообщения ESP32_MySQL.");
				_errCode = Error::QUERY_ERROR;
			}

			return _errCode;

		}

		//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Проверяет активна ли команда открытия у замка с указанным lockId
		// Возвращает код выполнения запроса и openCmd=true если активна
		Error checkLockOpenCmd(uint32_t lockId, bool& openCmd) {

			ESP32_MySQL_Query _mysqlQueryMem(&connection);    	        	// Создать экземпляр query
			Error _errCode = Error::NO_ERROR;   							// Инициализация возвращаемого кода ошибки функции
			openCmd = false;

			// Составить строку запроса
			String _request = String("SELECT ") + DB_CONFIG.COL_OPEN_CMD
						+ " FROM " + DB_CONFIG.DB_NAME + "." + DB_CONFIG.TABLE_LOCKS 
						+ " WHERE " + DB_CONFIG.COL_LOCK_ID + " = " + lockId + ";";

			// Вывод запроса в Serial
			ESP32_MYSQL_DISPLAY1("mysqlCheckLockOpenCmd: отправка запроса: ",_request);

			// Выполнить запрос
			if (_mysqlQueryMem.execute(_request.c_str())) {
				// Успешное выполнение запроса
				// Прочитать в ответе колонки и строки
				column_names *_cols = _mysqlQueryMem.get_columns();
				row_values *_rows = _mysqlQueryMem.get_next_row();
				if (_rows != nullptr) {
					// Данные есть
					char* _strOpenCmd = _rows->values[0];		// Первая колонка - open_cmd
					// Проверка значения open_cmd
					if (_strOpenCmd == nullptr || _strOpenCmd[0] == '\0') {
						// Значение open_cmd пустое
						ESP32_MYSQL_DISPLAY("mysqlCheckLockOpenCmd: БД вернула пустое значение open_cmd.");
						openCmd = false;
						_errCode = Error::INCORRECT_DATA;
					}
					else {
						// Значение open_cmd не пустое
						if (
							(strcmp(_strOpenCmd, "0") != 0) &&
							(strcmp(_strOpenCmd, "1") != 0)
						) {
							// Значение open_cmd не является 0 или 1
							ESP32_MYSQL_DISPLAY1("mysqlCheckLockOpenCmd: БД вернула значение open_cmd, отличающееся от 0 или 1: ",_strOpenCmd);
							_errCode = Error::INCORRECT_DATA;
						}
						else {
							// Значение open_cmd допустимо - является 0 или 1
							openCmd = (strcmp(_strOpenCmd, "1") == 0);
							_errCode = Error::NO_ERROR;
						}
					}
					// Дочитать результат SELECT до конца чтобы данные не остались в буфере и не вышли в начале следующего запроса
					uint32_t _dataCounter = 0;
					while (_mysqlQueryMem.get_next_row() != NULL) {
						// Вызывать get_next_row пока она не вернет NULL 
						_dataCounter++;
					}
					if (_dataCounter > 0) {
						ESP32_MYSQL_DISPLAY("mysqlCheckLockOpenCmd: в ответ на SELECT пришло слишком много данных, проверь уникальность lock_id!");
						_errCode = Error::INCORRECT_DATA;
						openCmd = false;
					}
				}
				else {
					// Данных нет
					ESP32_MYSQL_DISPLAY("mysqlCheckLockOpenCmd: в ответе нет значения / SELECT не нашел ни одной строки.");
					_errCode = Error::LOCK_NOT_FOUND;
				}
			}
			else {
				// Ошибка при выполнении запроса
				ESP32_MYSQL_DISPLAY("mysqlCheckLockOpenCmd: ошибка выполнения запроса SELECT (ошибка _mysqlQueryMem.execute), код ош. см. debug сообщения ESP32_MySQL.");
				_errCode = Error::QUERY_ERROR;
			}

			return _errCode;
		}

};

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
#endif // CyberwallMySQL_h
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////