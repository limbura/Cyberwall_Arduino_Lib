// Методы для устройств, осуществляющие работу с БД MySQL

#ifndef CyberwallMySQL_h
#define CyberwallMySQL_h

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// ОТЛАДОЧНАЯ ИНФОРМАЦИЯ //
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

// Эти макросы должны быть объявлены ДО ПОДКЛЮЧЕНИЯ БИБЛИОТЕКИ ESP32_MySQL иначе не будут работать

// Терминал вывода отладочной информации
#define 			ESP32_MYSQL_DEBUG_PORT		Serial
// Таймаут ожидания отдельных пакетов вне выполнения SQL-запроса, например при подключении и авторизации (мс)
#define 			ESP32_MYSQL_DATA_TIMEOUT 	3000U  // 3 секунды
// Детальность отладочной информации по работе с БД MySQL которая выводится в Serial
#define 			_ESP32_MYSQL_LOGLEVEL_  	0       				// Debug Level from 0 to 4

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// БИБЛИОТЕКИ //
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

#include <Arduino.h>
#include <SimpleSerialPrint.h>
#include <ESP32_MySQL_Eres.h>					// MySQL - локальный форк т.к. в библиотеки делал правки
#include <errno.h>								// Для проверок корректности полученных от БД данных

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
			QUERY_ERROR				= 6,    	// Ошибка при выполнении запроса к БД (БД вернула Error в ответ на запрос либо таймаут ожидания ответа, разрыв соединения, повреждение пакетов, проблемы связи)
			INCORRECT_DATA			= 7,		// Формат полученных от БД данных отличается от ожидаемого
			LOCK_NOT_FOUND			= 8,		// Замок с таким lockId не найден в БД
			ACCESS_ALREADY_GRANTED	= 9,		// Указанный пользователь уже имеет право открывать указанный замок
			ACCESS_ALREADY_REVOKED	= 10		// Указанный пользователь итак не имеет права открывать указанный замок
		};

	private:

		const uint32_t QUERY_TIMEOUT_FAST = 3000U;		// Таймаут на быстрые запросы к MySQL (мс)
		const uint32_t QUERY_TIMEOUT_SLOW = 5000U;		// Таймаут на более тяжеловесные запросы к MySQL (мс)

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
				ESP32_MYSQL_DISPLAY("CyberwallMySQLError: QUERY_ERROR: Ошибка при выполнении запроса к БД (БД вернула Error в ответ на запрос либо таймаут ожидания ответа, разрыв соединения, повреждение пакетов, проблемы связи).");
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
			Error _errCode = Error::INCORRECT_DATA;   						// Инициализация возвращаемого кода ошибки функции
			time = 0;                                                   	// Инициализация возвращаемого значения
			uint64_t _time = 0;

			// Составить строку запроса
			String _request = String("SELECT UNIX_TIMESTAMP();");

			// Вывод запроса в Serial
			ESP32_MYSQL_DISPLAY1("mysqlGetTime: отправка запроса: ",_request);

			// Отправить запрос
			if (_mysqlQueryMem.execute(_request.c_str(), QUERY_TIMEOUT_FAST)) {
				// Получен заголовок ответа
				// Прочитать в ответе колонки
				column_names *_cols = _mysqlQueryMem.get_columns();
				if (_cols != nullptr && _cols->num_fields == 1) {
					// Пришла одна не пустая колонка
					// Прочитать в ответе строки
					row_values *_rows = _mysqlQueryMem.get_next_row();
					if (_rows != nullptr && _rows->values[0] != nullptr) {
						// Строки пришли и нулевая из них не пуста
						// Прочитать нулевую строку
						char* _strTime = _rows->values[0];
						// Проверить что в нулевой строке допустимое число
						if (_strTime[0] >= '0' && _strTime[0] <= '9') {
							// Нулевая строка начинается с цифры
							errno = 0;
							char* _endPtr = nullptr;
							uint64_t _parsed = strtoull(_strTime, &_endPtr, 10);
							if (
								errno == 0 &&
								_endPtr != _strTime &&
								*_endPtr == '\0' &&
								_parsed <= UINT32_MAX
							) {
								// В нулевой строке допустимое число
								_time = _parsed;
								ESP32_MYSQL_DISPLAY1("mysqlGetTime: Полученное значение времени корректно: ", _time);
								_errCode = Error::NO_ERROR;
							}
							else {
								// В нулевой строке не число или его формат некорректный
								ESP32_MYSQL_DISPLAY1("mysqlGetTime: БД вернула некорректное или не числовое значение времени: ", _strTime);
								_errCode = Error::INCORRECT_DATA;
							}
						}
						else {
							// Нулевая строка начинается не с цифры
							ESP32_MYSQL_DISPLAY1("mysqlGetTime: БД вернула не числовое значение времени: ", _strTime);
							_errCode = Error::INCORRECT_DATA;
						}
						// Проверить что пришла ровно одна строка
						if (_mysqlQueryMem.get_next_row() != nullptr) {
							ESP32_MYSQL_DISPLAY("mysqlGetTime: получены лишние строки.");
							_time = 0;
							_errCode = Error::INCORRECT_DATA;
						}
					}
					else {
						// Строки не пришли либо нулевая из них ничего не содержит
						ESP32_MYSQL_DISPLAY("mysqlGetTime: БД не вернула ни одной строки либо первое значение в строке ничего не содержит.");
						_errCode = Error::INCORRECT_DATA;
					}
				}
				else {
					// Колонки не пришли или пришла не одна колонка
					ESP32_MYSQL_DISPLAY("mysqlGetTime: БД не вернула ни одной колонки либо их кол-во отличается от ожидаемой одной.");
					_errCode = Error::INCORRECT_DATA;
				}

				// Проверка что ответ БД завершился корректно
				if (!_mysqlQueryMem.finish()) {
					ESP32_MYSQL_DISPLAY("mysqlGetTime: ошибка завершения ответа MySQL (_mysqlQueryMem.finish).");
					_time = 0;
					_errCode = Error::QUERY_ERROR;
				}
			}
			else {
				// Ошибка выполнения запроса
				ESP32_MYSQL_DISPLAY("mysqlGetTime: ошибка запроса к БД: не удалось выполнить запрос к БД или получить корректный ответ, либо БД вернула ошибку в ответ на запрос.");
				_errCode = Error::QUERY_ERROR;
			}

			time = _time;
			return _errCode;

		}
	
		//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Читает баланс пользователя и его имя по указанному cardId и возвращает в balance и name
		// Если sourceLosa = true, читает losa, иначе money
		Error readBalanceAndName(uint64_t cardId, bool sourceLosa, int32_t& balance, String& name) {

			ESP32_MySQL_Query _mysqlQueryMem(&connection);     // Создать экземпляр query
			Error _errCode = Error::INCORRECT_DATA;            // Инициализация возвращаемого кода ошибки
			balance = 0;                                       // Инициализация возвращаемого баланса
			name = "";                                         // Инициализация возвращаемого имени

			// Временные значения, которые будут приняты только после успешного finish()
			int32_t _balance = 0;
			String _name = "";

			// Определить, читать деньги или социальный рейтинг
			const char* _colBalance;
			if (sourceLosa) {
				_colBalance = DB_CONFIG.COL_LOSA;
			}
			else {
				_colBalance = DB_CONFIG.COL_MONEY;
			}

			// Составить строку запроса
			String _request = String("SELECT ") + _colBalance + ", " + DB_CONFIG.COL_NAME
				+ " FROM " + DB_CONFIG.DB_NAME + "." + DB_CONFIG.TABLE_BALANCE
				+ " WHERE " + DB_CONFIG.COL_CARD_ID + " = '" + cardId + "';";

			// Вывод запроса в Serial
			ESP32_MYSQL_DISPLAY1("mysqlReadBalanceAndName: отправка запроса: ", _request);

			// Отправить запрос
			if (_mysqlQueryMem.execute(_request.c_str(), QUERY_TIMEOUT_FAST)) {
				// Получен заголовок ответа
				// Прочитать колонки
				column_names* _cols = _mysqlQueryMem.get_columns();

				if (_cols != nullptr && _cols->num_fields == 2) {
					// Пришли две колонки, как и ожидалось
					// Прочитать первую строку
					row_values* _rows = _mysqlQueryMem.get_next_row();

					if (_rows != nullptr) {
						// Строка получена
						char* _strBalance = _rows->values[0];  // Первая колонка - баланс
						char* _strName = _rows->values[1];     // Вторая колонка - имя

						// Проверить, что баланс присутствует
						if (_strBalance != nullptr && _strBalance[0] != '\0') {
							// Значение баланса не пустое
							// Проверить допустимое начало числа (цифра или минус)
							if ((_strBalance[0] >= '0' && _strBalance[0] <= '9') ||
								_strBalance[0] == '-') {

								errno = 0;
								char* _endPtr = nullptr;
								int64_t _parsed = strtoll(_strBalance, &_endPtr, 10);

								// Проверить корректность числа и диапазон int32_t
								if (
									errno == 0 &&
									_endPtr != _strBalance &&
									*_endPtr == '\0' &&
									_parsed >= INT32_MIN &&
									_parsed <= INT32_MAX
								) {
									// Получено допустимое значение баланса
									_balance = static_cast<int32_t>(_parsed);

									// Проверить имя пользователя
									if (_strName != nullptr) {
										// Имя не NULL
										if (_strName[0] != '\0') {
											// Имя заполнено
											_name = String(_strName);
										}
										else {
											// Имя является пустой строкой, это допустимо
											ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: поле имени не заполнено, используем пустую строку.");
										}
									}
									else {
										// Имя является NULL, это допустимо
										ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: БД вернула NULL вместо имени, используем пустую строку.");
									}

									// Значения соответствуют ожидаемому формату
									_errCode = Error::NO_ERROR;
								}
								else {
									// Значение баланса не является корректным int32_t
									ESP32_MYSQL_DISPLAY1("mysqlReadBalanceAndName: БД вернула некорректный баланс или значение вне диапазона int32_t: ", _strBalance);
									_errCode = Error::INCORRECT_DATA;
								}
							}
							else {
								// Значение баланса начинается с недопустимого символа
								ESP32_MYSQL_DISPLAY1("mysqlReadBalanceAndName: БД вернула нечисловое значение баланса: ", _strBalance);
								_errCode = Error::INCORRECT_DATA;
							}
						}
						else {
							// Баланс отсутствует или является пустой строкой
							ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: БД вернула NULL или пустое значение баланса.");
							_errCode = Error::INCORRECT_DATA;
						}

						// Проверить, что пришла ровно одна строка
						if (_mysqlQueryMem.get_next_row() != nullptr) {
							ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: получены лишние строки, проверь уникальность card_id!");
							_errCode = Error::INCORRECT_DATA;
						}
					}
					else {
						// Первая строка отсутствует либо произошла ошибка чтения
						if (_mysqlQueryMem.has_error()) {
							ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: ошибка чтения строки ответа MySQL.");
							_errCode = Error::QUERY_ERROR;
						}
						else {
							// SELECT корректно завершился без строк
							ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: пользователь с указанным cardId не найден.");
							_errCode = Error::USER_NOT_FOUND;
						}
					}
				}
				else {
					// Не удалось прочитать колонки или их количество неверно
					if (_mysqlQueryMem.has_error()) {
						ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: ошибка чтения колонок ответа MySQL.");
						_errCode = Error::QUERY_ERROR;
					}
					else {
						ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: БД вернула неверное количество колонок, ожидалось две.");
						_errCode = Error::INCORRECT_DATA;
					}
				}

				// Проверить, что весь ответ БД завершился корректно
				if (!_mysqlQueryMem.finish()) {
					ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: ошибка завершения ответа MySQL (_mysqlQueryMem.finish).");
					_errCode = Error::QUERY_ERROR;
				}
			}
			else {
				// Ошибка выполнения запроса
				ESP32_MYSQL_DISPLAY("mysqlReadBalanceAndName: не удалось выполнить запрос к БД или получить корректный ответ, либо БД вернула ошибку.");
				_errCode = Error::QUERY_ERROR;
			}

			// Финальное решение: передавать значения только при полном успехе
			if (_errCode == Error::NO_ERROR) {
				balance = _balance;
				name = _name;

				ESP32_MYSQL_DISPLAY3("mysqlReadBalanceAndName: чтение успешно, имя: ", name, ", баланс: ", balance);
			}

			return _errCode;
		}

		
		//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Переводит amount баланса от пользователя с senderCardId пользователю с receiverCardId
		// Если sourceLosa = true, влияет на losa, иначе на money.
		// Amount должно быть положительным. Если в результате баланс отправителя должен стать отрицательным, не выполняет перевод
		Error transferBalance(uint64_t senderCardId, uint64_t receiverCardId, uint32_t amount, bool sourceLosa) {

			ESP32_MySQL_Query _mysqlQueryMem(&connection);		// Создать экземпляр query
			Error _errCode = Error::INCORRECT_DATA;             // Инициализация возвращаемого кода ошибки функции

			// Составить запрос
			String _request = String("CALL ") + DB_CONFIG.DB_NAME + ".transferBalanceTerminal(" + senderCardId + ", " + receiverCardId + ", " + amount + ", " + sourceLosa + ");";

			// Вывод запроса в Serial
			ESP32_MYSQL_DISPLAY1("mysqlTransferBalance: отправка запроса: ", _request);

			// Отправить запрос
			if (_mysqlQueryMem.execute(_request.c_str(), QUERY_TIMEOUT_SLOW)) {
				// Получен заголовок ответа
				// Прочитать колонки
				column_names* _cols = _mysqlQueryMem.get_columns();

				if (_cols != nullptr && _cols->num_fields == 1) {
					// Пришла одна колонка, содержащая код результата процедуры
					// Прочитать первую строку
					row_values* _rows = _mysqlQueryMem.get_next_row();

					if (_rows != nullptr && _rows->values[0] != nullptr) {
						// Строка получена, значение кода ошибки не NULL
						char* _strErrCodeFromMySql = _rows->values[0];

						// Проверить что в нулевой строке допустимое число
						if (_strErrCodeFromMySql[0] >= '0' && _strErrCodeFromMySql[0] <= '9') {
							// Нулевая строка начинается с цифры
							errno = 0;
							char* _endPtr = nullptr;
							uint64_t _parsed = strtoull(_strErrCodeFromMySql, &_endPtr, 10);

							if (
								errno == 0 &&
								_endPtr != _strErrCodeFromMySql &&
								*_endPtr == '\0'
							) {
								// Получено корректное целое неотрицательное число
								// Проверить допустимый диапазон кодов процедуры
								if (_parsed <= static_cast<uint8_t>(Error::RECEIVER_OVERFLOW)) {
									// Код процедуры допустим: 0, 1, 2, 3 или 4
									_errCode = static_cast<Error>(static_cast<uint8_t>(_parsed));
									ESP32_MYSQL_DISPLAY1("mysqlTransferBalance: получен код результата процедуры: ", static_cast<uint8_t>(_errCode));
								}
								else {
									// Код является числом, но не предусмотрен для данной процедуры
									ESP32_MYSQL_DISPLAY1("mysqlTransferBalance: БД вернула неожиданный код результата процедуры: ", _strErrCodeFromMySql);
									_errCode = Error::INCORRECT_DATA;
								}
							}
							else {
								// Значение не является корректным целым числом
								ESP32_MYSQL_DISPLAY1("mysqlTransferBalance: БД вернула некорректный или нечисловой код результата: ", _strErrCodeFromMySql);
								_errCode = Error::INCORRECT_DATA;
							}
						}
						else {
							// Значение начинается не с цифры
							ESP32_MYSQL_DISPLAY1("mysqlTransferBalance: БД вернула нечисловой код результата: ", _strErrCodeFromMySql);
							_errCode = Error::INCORRECT_DATA;
						}

						// Проверить что пришла ровно одна строка
						if (_mysqlQueryMem.get_next_row() != nullptr) {
							ESP32_MYSQL_DISPLAY("mysqlTransferBalance: получены лишние строки в результате процедуры.");
							_errCode = Error::INCORRECT_DATA;
						}
					}
					else {
						// Первая строка не пришла или значение NULL
						if (_mysqlQueryMem.has_error()) {
							// Ошибка чтения строки результата
							ESP32_MYSQL_DISPLAY("mysqlTransferBalance: ошибка чтения строки результата процедуры.");
							_errCode = Error::QUERY_ERROR;
						}
						else {
							// Строка отсутствует либо значение NULL
							ESP32_MYSQL_DISPLAY("mysqlTransferBalance: процедура не вернула код результата либо вернула NULL.");
							_errCode = Error::INCORRECT_DATA;
						}
					}
				}
				else {
					// Колонки не пришли или их количество отличается от ожидаемого
					if (_mysqlQueryMem.has_error()) {
						// Ошибка чтения колонок
						ESP32_MYSQL_DISPLAY("mysqlTransferBalance: ошибка чтения колонок ответа MySQL.");
						_errCode = Error::QUERY_ERROR;
					}
					else {
						// Структура ответа отличается от ожидаемой
						ESP32_MYSQL_DISPLAY("mysqlTransferBalance: БД не вернула колонку с кодом результата либо вернула лишние колонки.");
						_errCode = Error::INCORRECT_DATA;
					}
				}

				// Проверка что ответ БД завершился корректно
				if (!_mysqlQueryMem.finish()) {
					ESP32_MYSQL_DISPLAY("mysqlTransferBalance: ошибка завершения ответа MySQL (_mysqlQueryMem.finish). Результат перевода не подтвержден.");
					_errCode = Error::QUERY_ERROR;
				}
			}
			else {
				// Ошибка выполнения запроса
				ESP32_MYSQL_DISPLAY("mysqlTransferBalance: ошибка запроса к БД: не удалось выполнить запрос или получить корректный ответ, либо БД вернула ошибку.");
				_errCode = Error::QUERY_ERROR;
			}

			// Финальное решение
			if (_errCode == Error::NO_ERROR) {
				ESP32_MYSQL_DISPLAY("mysqlTransferBalance: процедура завершилась успешно, перевод выполнен.");
			}
			else {
				if (_errCode == Error::QUERY_ERROR || _errCode == Error::INCORRECT_DATA) {
					ESP32_MYSQL_DISPLAY("mysqlTransferBalance: результат выполнения перевода не может быть достоверно определён.");
				}
				else {
					ESP32_MYSQL_DISPLAY1("mysqlTransferBalance: процедура завершилась, операция отклонена с кодом: ",static_cast<uint8_t>(_errCode));
				}
			}

			return _errCode;
		}
		
		//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Проверяет есть ли у cardId право открывать замок lockId
		// Возвращает код ошибки вызова процедуры, право доступа возвращается в accessGranted
		Error checkLockAccess(uint32_t lockId, uint64_t cardId, bool& accessGranted) {

			ESP32_MySQL_Query _mysqlQueryMem(&connection);             // Создать экземпляр query
			Error _errCode = Error::INCORRECT_DATA;                    // Инициализация возвращаемого кода ошибки функции
			accessGranted = false;                                     // По умолчанию доступ запрещен
			bool _accessGranted = false;                               // Временное значение, до успешного завершения ответа

			// Составить запрос
			String _request = String("CALL ") + DB_CONFIG.DB_NAME + ".checkLockAccess(" + lockId + ", " + cardId + ");";

			// Вывод запроса в Serial
			ESP32_MYSQL_DISPLAY1("mysqlCheckLockAccess: отправка запроса: ", _request);

			// Выполнить запрос
			if (_mysqlQueryMem.execute(_request.c_str(), QUERY_TIMEOUT_FAST)) {
				// Получен заголовок ответа
				// Прочитать колонки
				column_names* _cols = _mysqlQueryMem.get_columns();

				if (_cols != nullptr && _cols->num_fields == 2) {
					// В ответе от БД содержится 2 столбца
					// Прочитать первую строку ответа
					row_values* _rows = _mysqlQueryMem.get_next_row();

					if (_rows != nullptr) {
						// Данные есть
						// Проверить наличие обоих значений
						if (_rows->values[0] != nullptr && _rows->values[1] != nullptr) {
							// Оба значения присутствуют
							char* _strAccessGranted = _rows->values[0];
							char* _strErrCodeFromMySql = _rows->values[1];

							// Проверить accessGranted
							if (
								strcmp(_strAccessGranted, "0") == 0 ||
								strcmp(_strAccessGranted, "1") == 0
							) {
								// Значение accessGranted допустимое - 0 или 1
								// Проверить код ошибки процедуры
								if (_strErrCodeFromMySql[0] >= '0' && _strErrCodeFromMySql[0] <= '9') {
									// Значение кода ошибки начинается с цифры
									errno = 0;
									char* _endPtr = nullptr;
									uint64_t _parsed = strtoull(_strErrCodeFromMySql, &_endPtr, 10);

									if (
										errno == 0 &&
										_endPtr != _strErrCodeFromMySql &&
										*_endPtr == '\0'
									) {
										// Получено корректное целое неотрицательное число
										// Проверить что код ошибки предусмотрен для процедуры
										if (
											_parsed == static_cast<uint8_t>(Error::NO_ERROR) ||
											_parsed == static_cast<uint8_t>(Error::USER_NOT_FOUND) ||
											_parsed == static_cast<uint8_t>(Error::LOCK_NOT_FOUND)
										) {
											// Получен допустимый код результата процедуры
											_errCode = static_cast<Error>(static_cast<uint8_t>(_parsed));

											if (_errCode == Error::NO_ERROR) {
												// Процедура выполнена успешно
												// Сохранить полученное право доступа во временную переменную
												_accessGranted = (strcmp(_strAccessGranted, "1") == 0);
												ESP32_MYSQL_DISPLAY1("mysqlCheckLockAccess: получено значение accessGranted: ",	_accessGranted);
											}
											else {
												// Процедура вернула код ошибки
												// При любом коде ошибки доступ должен быть запрещен
												_accessGranted = false;
												ESP32_MYSQL_DISPLAY1("mysqlCheckLockAccess: процедура вернула код ошибки: ", static_cast<uint8_t>(_errCode));
											}
										}
										else {
											// Код является числом, но не предусмотрен для процедуры
											ESP32_MYSQL_DISPLAY1("mysqlCheckLockAccess: БД вернула неизвестный код ошибки процедуры: ",	_strErrCodeFromMySql);
											_errCode = Error::INCORRECT_DATA;
										}
									}
									else {
										// Значение кода ошибки не является корректным числом
										ESP32_MYSQL_DISPLAY1("mysqlCheckLockAccess: БД вернула некорректное значение errCode: ", _strErrCodeFromMySql);
										_errCode = Error::INCORRECT_DATA;
									}
								}
								else {
									// Значение кода ошибки начинается не с цифры
									ESP32_MYSQL_DISPLAY1("mysqlCheckLockAccess: БД вернула нечисловое значение errCode: ", _strErrCodeFromMySql);
									_errCode = Error::INCORRECT_DATA;
								}
							}
							else {
								// Значение accessGranted не является 0 или 1
								ESP32_MYSQL_DISPLAY1("mysqlCheckLockAccess: БД вернула недопустимое значение accessGranted: ", _strAccessGranted);
								_errCode = Error::INCORRECT_DATA;
							}
						}
						else {
							// Одно или оба значения отсутствуют
							if (_rows->values[0] == nullptr) {
								ESP32_MYSQL_DISPLAY("mysqlCheckLockAccess: БД вернула NULL вместо accessGranted.");
							}
							if (_rows->values[1] == nullptr) {
								ESP32_MYSQL_DISPLAY("mysqlCheckLockAccess: БД вернула NULL вместо errCode.");
							}
							_errCode = Error::INCORRECT_DATA;
						}

						// Проверить что пришла ровно одна строка
						if (_mysqlQueryMem.get_next_row() != nullptr) {
							ESP32_MYSQL_DISPLAY("mysqlCheckLockAccess: получены лишние строки, проверь код процедуры, БД, уникальность card_id и lock_id!");
							_errCode = Error::INCORRECT_DATA;
						}
					}
					else {
						// Строки не пришли либо произошла ошибка чтения
						if (_mysqlQueryMem.has_error()) {
							ESP32_MYSQL_DISPLAY("mysqlCheckLockAccess: ошибка чтения строки ответа MySQL.");
							_errCode = Error::QUERY_ERROR;
						}
						else {
							// Процедура не вернула ни одной строки
							ESP32_MYSQL_DISPLAY("mysqlCheckLockAccess: процедура не вернула ни одной строки с результатом проверки доступа.");
							_errCode = Error::INCORRECT_DATA;
						}
					}
				}
				else {
					// Колонки не пришли или пришло неверное количество
					if (_mysqlQueryMem.has_error()) {
						ESP32_MYSQL_DISPLAY("mysqlCheckLockAccess: ошибка чтения колонок ответа MySQL.");
						_errCode = Error::QUERY_ERROR;
					}
					else {
						ESP32_MYSQL_DISPLAY("mysqlCheckLockAccess: БД вернула неверное количество колонок, ожидалось две.");
						_errCode = Error::INCORRECT_DATA;
					}
				}

				// Проверка что ответ БД завершился корректно
				if (!_mysqlQueryMem.finish()) {
					ESP32_MYSQL_DISPLAY("mysqlCheckLockAccess: ошибка завершения ответа MySQL (_mysqlQueryMem.finish).");
					_accessGranted = false;
					_errCode = Error::QUERY_ERROR;
				}
			}
			else {
				// Ошибка выполнения запроса
				ESP32_MYSQL_DISPLAY("mysqlCheckLockAccess: ошибка запроса к БД: не удалось выполнить запрос к БД или получить корректный ответ, либо БД вернула ошибку в ответ на запрос.");
				_errCode = Error::QUERY_ERROR;
			}

			// Передать право доступа только после успешного завершения всей операции
			if (_errCode == Error::NO_ERROR) {
				accessGranted = _accessGranted;
				ESP32_MYSQL_DISPLAY1("mysqlCheckLockAccess: проверка успешно завершена, accessGranted: ", accessGranted);
			}

			return _errCode;
		}

		
		//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Проверяет активна ли команда открытия у замка с указанным lockId
		// Возвращает код выполнения запроса и openCmd=true если активна
		Error checkLockOpenCmd(uint32_t lockId, bool& openCmd) {

			ESP32_MySQL_Query _mysqlQueryMem(&connection);             // Создать экземпляр query
			Error _errCode = Error::INCORRECT_DATA;                    // Инициализация возвращаемого кода ошибки функции
			openCmd = false;                                           // Инициализация возвращаемого значения
			bool _openCmd = false;                                     // Временное значение, до успешного завершения ответа

			// Составить строку запроса
			String _request = String("SELECT ") + DB_CONFIG.COL_OPEN_CMD
						+ " FROM " + DB_CONFIG.DB_NAME + "." + DB_CONFIG.TABLE_LOCKS
						+ " WHERE " + DB_CONFIG.COL_LOCK_ID + " = " + lockId + ";";

			// Вывод запроса в Serial
			ESP32_MYSQL_DISPLAY1("mysqlCheckLockOpenCmd: отправка запроса: ", _request);

			// Отправить запрос
			if (_mysqlQueryMem.execute(_request.c_str(), QUERY_TIMEOUT_FAST)) {
				// Получен заголовок ответа
				// Прочитать в ответе колонки
				column_names* _cols = _mysqlQueryMem.get_columns();

				if (_cols != nullptr && _cols->num_fields == 1) {
					// Пришла одна колонка, как и ожидалось
					// Прочитать первую строку
					row_values* _rows = _mysqlQueryMem.get_next_row();

					if (_rows != nullptr) {
						// Данные есть
						char* _strOpenCmd = _rows->values[0];     // Первая колонка - open_cmd

						// Проверить наличие значения open_cmd
						if (_strOpenCmd != nullptr) {
							// Значение open_cmd не NULL
							if (_strOpenCmd[0] != '\0') {
								// Значение open_cmd не пустое
								// Проверить что значение является 0 или 1
								if (
									strcmp(_strOpenCmd, "0") == 0 ||
									strcmp(_strOpenCmd, "1") == 0
								) {
									// Значение open_cmd допустимо - является 0 или 1
									_openCmd = (strcmp(_strOpenCmd, "1") == 0);
									_errCode = Error::NO_ERROR;
									ESP32_MYSQL_DISPLAY1("mysqlCheckLockOpenCmd: получено корректное значение open_cmd: ", _openCmd);
								}
								else {
									// Значение open_cmd отличается от 0 или 1
									ESP32_MYSQL_DISPLAY1("mysqlCheckLockOpenCmd: БД вернула недопустимое значение open_cmd, отличающееся от 0 или 1: ", _strOpenCmd);
									_errCode = Error::INCORRECT_DATA;
								}
							}
							else {
								// Значение open_cmd является пустой строкой
								ESP32_MYSQL_DISPLAY("mysqlCheckLockOpenCmd: БД вернула пустую строку вместо open_cmd.");
								_errCode = Error::INCORRECT_DATA;
							}
						}
						else {
							// Значение open_cmd отсутствует
							ESP32_MYSQL_DISPLAY("mysqlCheckLockOpenCmd: БД вернула NULL вместо open_cmd.");
							_errCode = Error::INCORRECT_DATA;
						}

						// Проверить что пришла ровно одна строка
						if (_mysqlQueryMem.get_next_row() != nullptr) {
							ESP32_MYSQL_DISPLAY("mysqlCheckLockOpenCmd: получены лишние строки, проверь уникальность lock_id!");
							_errCode = Error::INCORRECT_DATA;
						}
					}
					else {
						// Первая строка отсутствует либо произошла ошибка чтения
						if (_mysqlQueryMem.has_error()) {
							// Ошибка чтения строки ответа
							ESP32_MYSQL_DISPLAY("mysqlCheckLockOpenCmd: ошибка чтения строки ответа MySQL.");
							_errCode = Error::QUERY_ERROR;
						}
						else {
							// SELECT корректно завершился без строк
							ESP32_MYSQL_DISPLAY("mysqlCheckLockOpenCmd: замок с указанным lockId не найден в БД.");
							_errCode = Error::LOCK_NOT_FOUND;
						}
					}
				}
				else {
					// Колонки не пришли или их количество отличается от ожидаемого
					if (_mysqlQueryMem.has_error()) {
						// Ошибка чтения колонок
						ESP32_MYSQL_DISPLAY("mysqlCheckLockOpenCmd: ошибка чтения колонок ответа MySQL.");
						_errCode = Error::QUERY_ERROR;
					}
					else {
						// Структура ответа отличается от ожидаемой
						ESP32_MYSQL_DISPLAY("mysqlCheckLockOpenCmd: БД вернула неверное количество колонок, ожидалась одна.");
						_errCode = Error::INCORRECT_DATA;
					}
				}

				// Проверка что ответ БД завершился корректно
				if (!_mysqlQueryMem.finish()) {
					ESP32_MYSQL_DISPLAY("mysqlCheckLockOpenCmd: ошибка завершения ответа MySQL (_mysqlQueryMem.finish).");
					_errCode = Error::QUERY_ERROR;
				}
			}
			else {
				// Ошибка выполнения запроса
				ESP32_MYSQL_DISPLAY("mysqlCheckLockOpenCmd: ошибка запроса к БД: не удалось выполнить запрос к БД или получить корректный ответ, либо БД вернула ошибку в ответ на запрос.");
				_errCode = Error::QUERY_ERROR;
			}

			// Передать команду открытия только после успешного завершения всего запроса
			if (_errCode == Error::NO_ERROR) {
				openCmd = _openCmd;
				ESP32_MYSQL_DISPLAY1("mysqlCheckLockOpenCmd: чтение успешно, openCmd: ", openCmd);
			}

			return _errCode;
		}

		//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
		// Сбрасывает команду открытия замка у замка с указанным lockId
		// Важно - если замок с таким lockId не найден или по любой другой причине ни одна строка в БД не было изменена, также вернет NO_ERROR
		Error resetLockOpenCmd(uint32_t lockId) {

			ESP32_MySQL_Query _mysqlQueryMem(&connection);     // Создать экземпляр query
			Error _errCode = Error::QUERY_ERROR;               // Инициализация возвращаемого кода ошибки функции

			// Составить строку запроса
			String _request = String("UPDATE ") + DB_CONFIG.DB_NAME + "." + DB_CONFIG.TABLE_LOCKS
						+ " SET " + DB_CONFIG.COL_OPEN_CMD + " = 0"
						+ " WHERE " + DB_CONFIG.COL_LOCK_ID + " = " + lockId + ";";

			// Вывод запроса в Serial
			ESP32_MYSQL_DISPLAY1("mysqlResetLockOpenCmd: отправка запроса: ", _request);

			// Отправить запрос
			if (_mysqlQueryMem.execute(_request.c_str(), QUERY_TIMEOUT_FAST)) {
				// Получен ответ от БД
				// Проверить что ответ БД завершился корректно
				if (_mysqlQueryMem.finish()) {
					// Ответ UPDATE успешно завершен
					// Проверить количество измененных строк
					int32_t _rowsAffected = _mysqlQueryMem.get_rows_affected();

					if (_rowsAffected == 0 || _rowsAffected == 1) {
						// Изменена одна строка или изменение не потребовалось
						ESP32_MYSQL_DISPLAY1("mysqlResetLockOpenCmd: запрос выполнен успешно, изменено строк: ", _rowsAffected);
						_errCode = Error::NO_ERROR;
					}
					else {
						// Количество измененных строк отличается от допустимого
						ESP32_MYSQL_DISPLAY1("mysqlResetLockOpenCmd: БД вернула недопустимое количество измененных строк, ВЕРОЯТНО ЭТИ СТРОКИ БЫЛИ ИЗМЕНЕНЫ В БД, проверь уникальность lock_id. Изменено строк: ", _rowsAffected);
						_errCode = Error::INCORRECT_DATA;
					}
				}
				else {
					// Ошибка завершения ответа UPDATE
					ESP32_MYSQL_DISPLAY("mysqlResetLockOpenCmd: ошибка завершения ответа MySQL (_mysqlQueryMem.finish). Результат сброса команды неизвестен.");
					_errCode = Error::QUERY_ERROR;
				}
			}
			else {
				// Ошибка выполнения запроса
				ESP32_MYSQL_DISPLAY("mysqlResetLockOpenCmd: ошибка запроса к БД: не удалось выполнить запрос к БД или получить корректный ответ, либо БД вернула ошибку в ответ на запрос.");
				_errCode = Error::QUERY_ERROR;
			}

			return _errCode;
		}

};

//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
#endif // CyberwallMySQL_h
//////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////