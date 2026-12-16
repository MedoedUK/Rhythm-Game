#define NOMINMAX //Отключает макросы min и max, чтобы не конфликтовали с std::min и std::max
#include <windows.h>
#include <commdlg.h>
#include <iostream>
#include <string>
#include <vector>
#include <cmath>
#include <cstdlib>
#include <ctime> //Нужен для time(nullptr), чтобы rand() давал разные числа при каждом запуске
#include <SFML/Graphics.hpp>
#include <SFML/Audio.hpp>
#include <filesystem> //Нужен для filesystem::path, чтобы пути с русскими буквами читались правильно
using namespace std;
using namespace sf;

const int WIDTH = 800; //Ширина окна
const int HEIGHT = 600; //Высота окна
const int LANES = 4; //Количество дорожек
const float LANE_WIDTH = 100; //Ширина дорожки
const float START_X = (WIDTH - LANES * LANE_WIDTH) / 2; //Ставит поле по центру. Левый край поля
const float TARGET_Y = 500; //Высота линии попадания
const float NOTE_SPEED = 400; //Скорость движения нот
const float HIT_WINDOW = 0.15f; //Допуск попадания (в секундах)

filesystem::path chooseFile() //Функция для выбора файла. Возвращает путь типа filesystem::path (он понимает русские буквы)
{
	OPENFILENAMEW ofn = {}; //W-версия структуры работает с широкими символами (wchar_t)
	wchar_t file[260] = {}; //Буфер для имени файла из широких символов

	ofn.lStructSize = sizeof(ofn);
	ofn.lpstrFile = file; //Буфер для имени файла (массив)
	ofn.nMaxFile = 260; //Размер буфера в СИМВОЛАХ (не в байтах, поэтому sizeof здесь нельзя)
	ofn.lpstrFilter = L"Audio Files\0*.ogg;*.wav;*.flac;*.mp3\0"; //Буква L перед строкой делает её широкой
	ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST; //путь и файлы должны существовать

	if (GetOpenFileNameW(&ofn)) //W-версия функции выбора файла
		return file;
	return "";
}

/*
	Звук разбивается на кусочки по 0.02 секунды и считается громкость каждого
	Для каждого куска сравнивается громкость со средней громкостью за последние 20 таких кусков (это 0.4 секунды)
	Если громче в 1.3 раза и прошло больше 0.22 секунды с прошлой ноты, это удар, создаётся нота
*/
struct Note
{
	int lane = 0; //номер дорожки 0-3
	float time = 0.f; //секунда песни, когда нота должна быть сыграна
	bool done = false; //попадание или промах
};

vector<Note> generateNotes(const SoundBuffer& audio) //Функция для генерации нот из аудио.Принимает звук возвращает массив нот. Const читает звук, но не изменяет его. &-ссылка на объект, чтобы не копировать его
{
	vector<Note> notes; //динамичный массив нот
	const short* samples = audio.getSamples(); //Получает массив чисел звука. * это указатель. samples хранит не само аудиозначение а адрес памяти, где находятся аудиоданные типа short. short - это 16 битное целое число, которое хранит значения звука от -32768 до 32767. audio.getSamples() Возвращает указатель на аудиоданные
	int sampleCount = (int)audio.getSampleCount(); //Количество чисел в массиве. getSampleCount() Возвращает количество сэмплов
	int sampleRate = audio.getSampleRate(); //Количество сэмплов в секунду (чисел)
	int channels = audio.getChannelCount(); //Количество дорожек звука (1 - моно, 2 - стерео)

	int window = (int)(sampleRate * 0.02f) * channels; //сколько чисел нужно взять из файла для анализа одного кусочка. sampleRate * 0.02f-Количество  в 0.02 секунды. * channels-Количество дорожек звука (1 - моно, 2 - стерео)

	//1 громкость каждого куска
	vector<float> loudness;	//динамичный массив громкости каждого куска
	for (int i = 0; i + window <= sampleCount; i += window) //цикл будет повторяться пока не дойдёт до конца массива чисел. i+=window-увеличивает i на размер окна, чтобы брать следующий кусочек
	{
		float sum = 0; //результаты вычислений громкости каждого кусочка. Каждый раз когда начинается новый кусок, громкость обнуляется
		for (int j = 0; j < window; j++) //цикл проходит по каждому числу в кусочке
		{
			float s = samples[i + j] / 32768.f;
			/*
			Преобразует число из диапазона - 32768 до 32767 в диапазон - 1 до 1. 32768.f - это float, чтобы деление было с плавающей точкой. 32768 было выбрано т.к это максимальное положительное значение 16 - битного аудиосемпла
			i+j номер числа, которое сейчас берётся из файла
			*/
			sum += s * s; //возводится в квадрат чтобы отрицательные значения не обнуляли громкость. Чем громче звук, тем больше  будет значение
		}
		loudness.push_back(sqrt(sum / window));
		/*
		sum / window-Сумма квадратов делится на количество чисел в кусочке, чтобы получить среднее значение громкости
		sqrt-берёт квадратный корень, чтобы вернуть громкость в диапазон от 0 до 1
		push_back-добавляет громкость в массив
		*/
	}


	float lastTime = -999; // время последней ноты, чтобы не создавать ноты слишком часто
	for (int i = 20; i < (int)loudness.size(); i++)
		/*
		начинаем с 20, чтобы было достаточно данных для среднего значения
		Каждый кусочек длится 20 миллисекунд. Т.е первые 0.4 секунды не анализируются для поиска ударов
		*/

	{
		float average = 0; //переменная для хранения средней громкости за последние 20 кусочков
		for (int j = i - 20; j < i; j++)
			/*
			цикл для подсчёта средней громкости за последние 20 кусочков
			например анализируется кусок 25. Тогда берутся громкости кусочков 5-24
			*/
			average += loudness[j];
		average /= 20; //средняя громкость 

		float time = (float)(i * window) / (sampleRate * channels);
		/*
		Узнаём время в секундах, когда нота должна быть сыграна
		например
		i-номер текущего куска
		window-сколько чисел в одном куске
		sampleRate * channels-количество чисел в секунду
		i = 50;
		window = 1764;
		sampleRate = 44100;
		channels = 2;
		50 * 1764 = 88200
		88200 / (44100 * 2) = 1 секунда
		*/
		if (loudness[i] > average * 1.3f && time - lastTime > 0.22f)
			/*
			поиск удара
			loudness[i] > average * 1.3f-текущий кусочек должен быть хотя бы на 30% громче, чем средняя громкость предыдущих 20 кусочков
			например average = 0.04;
			0.04 * 1.3 = 0.052;

			time - lastTime > 0.22f-проверка прошло не менее 0.22 секунд с последней ноты
			*/
		{
			Note note; //создаём ноту
			note.lane = rand() % LANES; //Рандомно выбирается дорожка для ноты
			note.time = time; //Время, когда нота должна быть сыграна
			notes.push_back(note); //Добавляем ноту в массив нот
			lastTime = time; //Обновляем время последней ноты (для интервала 0.22 секунды между нотами)
		}
	}
	return notes; //Возвращение массива нот со всеми найденными игровыми нотами. Каждая нота содержит дорожку и время, когда она должна быть сыграна
	/*
	Пример итогового массива нот:
	[
		{lane:0, time:1.2, done:false},
		{lane:2, time:1.5, done:false},
		{lane:1, time:2.0, done:false},
	]
	*/
}



int main()
{
	RenderWindow window(VideoMode({ WIDTH,HEIGHT }), U"Ритм-игра");
	window.setFramerateLimit(60); //Ограничение FPS

	Font font; //Шрифт
	if (!font.openFromFile("C:\\Windows\\Fonts\\arial.ttf")) //путь к шрифту
	{
		cout << "Шрифта нет\n";
		return 1;
	}

	//Главный экран: название игры и одна кнопка
	Text titleText(font, U"РИТМ-ИГРА", 46);
	titleText.setFillColor(Color(100, 190, 255));
	titleText.setPosition({ 270, 185 });

	RectangleShape startButton({ 280, 70 });
	startButton.setPosition({ 260, 290 });
	startButton.setFillColor(Color(40, 130, 220));
	startButton.setOutlineColor(Color::White);
	startButton.setOutlineThickness(2);

	Text buttonText(font, U"НАЧАТЬ ИГРУ", 25);
	buttonText.setFillColor(Color::White);
	buttonText.setPosition({ 315, 308 });

	bool startGame = false; //Показывает, перешёл ли пользователь к игре

	while (window.isOpen() && !startGame)
	{
		while (const auto event = window.pollEvent())
		{
			if (event->is<Event::Closed>())
				window.close();

			bool openInfo = false;

			if (const auto* key = event->getIf<Event::KeyPressed>())
			{
				if (key->code == Keyboard::Key::Enter ||
					key->code == Keyboard::Key::Space)
					openInfo = true;
			}

			if (const auto* mouse = event->getIf<Event::MouseButtonPressed>())
			{
				if (mouse->button == Mouse::Button::Left)
				{
					Vector2f mousePosition(
						static_cast<float>(mouse->position.x),
						static_cast<float>(mouse->position.y));

					if (startButton.getGlobalBounds().contains(mousePosition))
						openInfo = true;
				}
			}

			//По нажатию кнопки открывается отдельное окно с информацией о проекте
			if (openInfo)
			{
				RenderWindow infoWindow(VideoMode({ 1000, 800 }), U"Введение — информация о проекте");
				infoWindow.setFramerateLimit(60);

				Text infoHeading(font, U"ВВЕДЕНИЕ", 30);
				infoHeading.setFillColor(Color(100, 190, 255));
				infoHeading.setPosition({ 420, 18 });

				// Полный текст введения из курсовой работы
				Text introText(font,
					U"Компьютерные игры относятся к интерактивному программному обеспечению, в котором важны\n"
					U"скорость реакции, удобство управления и согласованность визуальных событий со звуковым\n"
					U"сопровождением. Особое место занимают ритм-игры. Игровой процесс в них строится вокруг\n"
					U"музыки, а игрок должен успеть прожимать клавишу в нужный момент.\n"
					U"\n"
					U"Одной из главных задач при разработке ритм-игры является подготовка игровых уровней. При\n"
					U"обычном создании автор вручную расставляет ноты и задаёт тайминги. Такой способ\n"
					U"обеспечивает точный контроль, однако требует слишком много времени и труда. Альтернативой\n"
					U"является автоматическая генерация уровня на основе аудиофайла.\n"
					U"\n"
					U"В работе рассматривается программа, загружающая выбранный пользователем аудиофайл,\n"
					U"анализирующая пики громкости и формирующая последовательность игровых нот. Во время\n"
					U"воспроизведения музыки ноты движутся по четырём вертикальным дорожкам к линии попадания.\n"
					U"Игрок нажимает соответствующие клавиши на клавиатуре.\n"
					U"\n"
					U"Актуальность темы: автоматизация создания игрового уровня. Программа не требует ручного\n"
					U"размещения каждой ноты. Раскладка нот формируется на основе звуковых данных. Реализация\n"
					U"демонстрирует совместное использование языка C++ и мультимедийной библиотеки SFML.\n"
					U"\n"
					U"Цель курсовой работы разработать ритм-игру на языке C++, в которой последовательность\n"
					U"игровых нот автоматически формируется на основе анализа выбранного аудиофайла.\n"
					U"\n"
					U"Для выполнения цели курсовой работы были поставлены следующие задачи:\n"
					U"\n"
					U"1. Изучить предметную область, принципы цифровой обработки аудиосигналов и выбрать\n"
					U"инструменты разработки.\n"
					U"\n"
					U"2. Спроектировать интерфейс и структуру приложения с учётом требований к игровому процессу.\n"
					U"\n"
					U"3. Разработать алгоритм анализа аудиофайла и генерации нот, реализовать воспроизведение\n"
					U"музыки, обработку клавиатуры и подсчёт очков.\n"
					U"\n"
					U"4. Провести тестирование приложения и оценить результаты его работы.\n"
					U"\n"
					U"Объект исследования – процесс разработки ритм-игры.\n"
					U"\n"
					U"Предмет исследования – анализ громкости аудиосигнала, поиск звуковых пиков для расстановки\n"
					U"нот и программная реализация игрового процесса.\n"
					U"\n"
					U"Практическая значимость заключается в создании приложения, позволяющего использовать\n"
					U"пользовательские аудиофайлы в качестве основы игрового уровня. Алгоритм оценивает только\n"
					U"общую громкость композиции. Он не распознаёт отдельные инструменты, а только формирует\n"
					U"последовательность игровых нот на основе обнаруженных изменений громкости аудиосигнала.",
					18);
				introText.setFillColor(Color(225, 225, 230));
				introText.setPosition({ 45, 10 });
				introText.setLineSpacing(1.25f);

				// Область прокрутки: весь текст введения доступен колесом мыши
				View introView(FloatRect({ 0.f, 0.f }, { 1000.f, 600.f }));
				introView.setViewport(FloatRect({ 0.f, 0.10f }, { 1.f, 0.75f }));
				float scrollOffset = 0.f;
				float contentHeight = introText.getLocalBounds().size.y;
				float maxScroll = contentHeight > 580.f ? contentHeight - 580.f : 0.f;

				RectangleShape infoStartButton({ 300, 58 });
				infoStartButton.setPosition({ 350, 715 });
				infoStartButton.setFillColor(Color(40, 130, 220));
				infoStartButton.setOutlineColor(Color::White);
				infoStartButton.setOutlineThickness(2);

				Text infoButtonText(font, U"ПЕРЕЙТИ К ИГРЕ", 22);
				infoButtonText.setFillColor(Color::White);
				infoButtonText.setPosition({ 390, 730 });

				while (infoWindow.isOpen() && !startGame)
				{
					while (const auto infoEvent = infoWindow.pollEvent())
					{
						if (infoEvent->is<Event::Closed>())
							infoWindow.close();

						if (const auto* wheel = infoEvent->getIf<Event::MouseWheelScrolled>())
						{
							scrollOffset -= wheel->delta * 45.f;
							if (scrollOffset < 0.f) scrollOffset = 0.f;
							if (scrollOffset > maxScroll) scrollOffset = maxScroll;
							introView.setCenter({ 500.f, 300.f + scrollOffset });
						}

						if (const auto* infoKey = infoEvent->getIf<Event::KeyPressed>())
						{
							if (infoKey->code == Keyboard::Key::Enter ||
								infoKey->code == Keyboard::Key::Space)
								startGame = true;
						}

						if (const auto* infoMouse = infoEvent->getIf<Event::MouseButtonPressed>())
						{
							if (infoMouse->button == Mouse::Button::Left)
							{
								Vector2f infoMousePosition(
									static_cast<float>(infoMouse->position.x),
									static_cast<float>(infoMouse->position.y));

								if (infoStartButton.getGlobalBounds().contains(infoMousePosition))
									startGame = true;
							}
						}
					}

					infoWindow.clear(Color(20, 20, 30));

					// Фоновый рисунок информационного окна
					for (int i = 0; i < LANES; i++)
					{
						RectangleShape laneBackground({ 95, 800 });
						laneBackground.setPosition({ 90.0f + i * 180.0f, 0 });
						laneBackground.setFillColor(Color(27, 27, 42));
						infoWindow.draw(laneBackground);
					}

					// Прокручиваемая область с полным введением
					infoWindow.setView(introView);
					infoWindow.draw(introText);
					infoWindow.setView(infoWindow.getDefaultView());

					// Заголовок и кнопка остаются на месте при прокрутке
					infoWindow.draw(infoHeading);
					infoWindow.draw(infoStartButton);
					infoWindow.draw(infoButtonText);
					infoWindow.display();
				}
			}
		}

		if (!window.isOpen() || startGame)
			break;

		window.clear(Color(20, 20, 30));

		//Декоративные вертикальные дорожки на фоне
		for (int i = 0; i < LANES; i++)
		{
			RectangleShape laneBackground({ 70, 600 });
			laneBackground.setPosition({ 120.0f + i * 145.0f, 0 });
			laneBackground.setFillColor(Color(35, 35, 50));
			window.draw(laneBackground);
		}

		window.draw(titleText);
		window.draw(startButton);
		window.draw(buttonText);
		window.display();
	}

	if (!window.isOpen())
		return 0; //Пользователь закрыл окно на главном экране

	window.setTitle(U"Ритм-игра");

	float currentTime = 0; //Хранение текущего времени воспроизведения в секундах
	filesystem::path path = chooseFile(); //Выбор музыкального файла после нажатия кнопки
	if (path.empty())
		return 0; //Если файл не выбран, программа завершает работу

	SoundBuffer audio; //Загружает весь звук в память для предварительного анализа
	if (!audio.loadFromFile(path))
	{
		cout << "Audio fail\n";
		return 1;
	}

	vector<Note> notes = generateNotes(audio); //Генерация нот из аудио
	cout << "Notes size: " << notes.size() << "\n";

	Music music; //Читает файл кусками во время игры
	if (!music.openFromFile(path))
	{
		cout << "Music fail\n";
		return 1;
	}

	Text scoreText(font, "", 24); //Текст счёта
	scoreText.setPosition({ 10, 10 });

	RectangleShape targetLine({ LANES * LANE_WIDTH, 4 });
	targetLine.setPosition({ START_X, TARGET_Y });

	Color colors[LANES] = { Color::Red, Color::Green, Color::Blue, Color::Yellow };
	Clock clock; //Таймер с начала игрового сеанса
	bool musicStarted = false;
	int score = 0;
	int miss = 0;

	float pressGlow[LANES] = { 0, 0, 0, 0 };
	float hitGlow[LANES] = { 0, 0, 0, 0 };

	Keyboard::Key keys[LANES] = {
		Keyboard::Key::D,
		Keyboard::Key::F,
		Keyboard::Key::J,
		Keyboard::Key::K,
	};

	while (window.isOpen()) //Главный цикл
	{
		while (const auto event = window.pollEvent()) //Обработка событий
		{
			if (event->is<Event::Closed>()) //Закрытие окна
				window.close();

			if (const auto* key = event->getIf<Event::KeyPressed>()) //Проверка действительно ли произошло нажатие
			{
				for (int lane = 0; lane < LANES; lane++) //поиск дорожки соответствующей нажатию
				{
					if (key->code != keys[lane])
						/*
						Сравнение нажатой клавиши с клавишей, которая соответствует текущей дорожке
						key-Указатель на информацию о нажатой клавише
						-> Обращение к полю через указатель
						code-код нажатой клавиши (D,F,J,K)
						*/
						continue; //Если не совпадает, переход к следующей дорожке

					pressGlow[lane] = 1; //клавишу этой дорожки нажали, поэтому дорожка засвечивается белым (даже если нота не попала)

					for (int i = 0; i < (int)notes.size(); i++) //Цикл проходится по всем нотам в массиве notes
					{
						if (notes[i].lane != lane || notes[i].done) //Проверка, находится ли нота на нужной дорожке и не была ли она уже обработана
							continue; //Если нота находится на другой дорожке или уже обработана, то скип её

						float diff = abs(notes[i].time - currentTime); //Вычисляем разницу между временем попадания ноты и текущим временем музыки. abs убирает отрицательный знак

						if (diff <= HIT_WINDOW)//проверка, попадает ли разница во времени в допустимый интервал (0.15 секунды)
						{
							notes[i].done = true; //отметка ноты как сыгранной (чтоб нельзя было получить за неё очки повторно)
							score += 100; //+100 очков за попадание
							hitGlow[lane] = 1; //попали по ноте, поэтому на линии вспыхивает цветная подсветка этой дорожки
							break; //завершение поиска, т.к нота уже была найдена и сыграна
						}
					}
				}
			}
		}

		if (!musicStarted && clock.getElapsedTime().asSeconds() >= 1)
			/*
			Проверка что музыка ещё не запущена
			с момента таймера прошла секунда
			*/
		{
			music.play(); //Запуск воспроизведения
			musicStarted = true; //музыка запущена, чтоб не запускать повторно
		}

		if (musicStarted) //проверка запущена ли музыка
			currentTime = music.getPlayingOffset().asSeconds(); //время, прошедшее с начала воспроизведения музыки. Записывается в currentTime

		for (int i = 0; i < (int)notes.size(); i++) //перебор всех нот
		{
			if (notes[i].done) //проверка была ли текущая нота обработана (сыграна или засчитана как пропущенная)
				continue;

			if (currentTime - notes[i].time > HIT_WINDOW) //проверка прошло ли допустимое время для нажатия клавиши
			{ //если условие выше выполнено, тогда
				notes[i].done = true; //Нота отмечается как обработанная
				miss++; //количество промахов увеличивается
				continue; //переход к след. ноте
			}
		}

		window.clear(Color(20, 20, 25)); //Стирает прошлый кадр

		for (int i = 0; i < LANES; i++) //Цикл по всем дорожкам. Рисуем подсветку (до границ и нот, чтобы она была под ними)
		{
			float laneX = START_X + i * LANE_WIDTH; //Левый край текущей дорожки

			RectangleShape press({ LANE_WIDTH, (float)HEIGHT }); //Прямоугольник на всю высоту дорожки для белой подсветки
			press.setPosition({ laneX, 0 }); //Ставим его на нужную дорожку
			press.setFillColor(Color(255, 255, 255, (unsigned char)(pressGlow[i] * 40))); //Белый цвет. 4-е число - прозрачность (0 невидимо, 255 полностью видно). Яркость * 40 даёт слабую подсветку
			window.draw(press); //Рисует белую подсветку

			Color c = colors[i]; //Цвет текущей дорожки, чтобы вспышка была того же цвета, что и нота
			RectangleShape flash({ LANE_WIDTH, 60 }); //Прямоугольник для вспышки на линии попадания
			flash.setPosition({ laneX, TARGET_Y - 28 }); //Ставим его вокруг линии попадания
			flash.setFillColor(Color(c.r, c.g, c.b, (unsigned char)(hitGlow[i] * 200))); //Цвет дорожки с прозрачностью. Яркость * 200 даёт яркую вспышку
			window.draw(flash); //Рисует цветную вспышку

			pressGlow[i] -= 0.08f; //Подсветка гаснет с каждым кадром. Чем меньше число, тем дольше горит
			hitGlow[i] -= 0.06f; //Вспышка тоже гаснет с каждым кадром
			if (pressGlow[i] < 0) pressGlow[i] = 0; //Яркость не должна уходить ниже нуля
			if (hitGlow[i] < 0) hitGlow[i] = 0; //Яркость не должна уходить ниже нуля
		}

		for (int i = 0; i <= LANES; i++) //5 линий для 4 дорожек
		{
			RectangleShape border({ 2, (float)HEIGHT });//Создает линии дорожек
			border.setPosition({ START_X + i * LANE_WIDTH, 0 }); //Ставит линии дорожек на свои места
			border.setFillColor(Color(100, 100, 100)); //Цвет линий дорожек
			window.draw(border); //Рисует линии дорожек
		}
		scoreText.setString(
			"Score: " + to_string(score) +
			" \nMiss: " + to_string(miss)); //Выводит текст на экран
		window.draw(scoreText); //Рисует текст
		window.draw(targetLine); //Рисует линию попадания

		for (int i = 0; i < (int)notes.size(); i++) //Цикл проходит по всем нотам в массиве notes
		{
			if (notes[i].done) //Проверка, была ли нота уже сыграна или пропущена
				continue; //Если да, пропускаем её и переходим к следующей ноте

			float y = TARGET_Y - (notes[i].time - currentTime) * NOTE_SPEED;
			/*
			Вычисляется вертикальная позиция ноты на экране

			TARGET_Y-линия попадания, к которой движется нота (500)
			notes[i].time-Время обнаруженного удара в аудио. i—номер ноты в массиве notes, .time — её время появления в секундах
			currentTime-текущее время воспроизведения музыки
			NOTE_SPEED-скорость движения ноты

			(notes[i].time-currentTime)-сколько секунд осталось до момента попадания

			Умножаем оставшееся время на скорость движения, чтобы узнать расстояние до линии попадания
			Вычитаем это расстояние из TARGET_Y, чтобы получить координату ноты по вертикали

			НАПРИМЕР
			TARGET_Y = 500
			notes[i].time = 3 (3 секунда музыки)
			currentTime = 2 (Сейчас находится на 2 секунде)
			NOTE_SPEED = 400

			y = 500 - (3 - 2) * 400
			y = 100

			Нота находится на высоте 100 пикселей и движется к линии попадания
			Когда currentTime станет равен notes[i].time, координата y будет равна TARGET_Y
			*/

			if (y > -50 && y < HEIGHT + 50) //проверка, находится ли нота в пределах видимости с запасом 50 пикселей
			{
				RectangleShape shape({ LANE_WIDTH - 8, 20 }); //Прямоугольник ноты. Ширина на 8 меньше дорожки, высота 20
				shape.setFillColor(colors[notes[i].lane]); //Цвет ноты в зависимости от дорожки
				shape.setPosition({ START_X + notes[i].lane * LANE_WIDTH + 4, y - 10 });
				/*
				Установка позиции ноты на экране
				START_X-левый край игрового поля
				notes[i].lan-
				notes[i].lane * LANE_WIDTH-смещение до нужной дорожки
				+ 4     -отступ от левого края дорожки
				y-10    -смещение вверх на 10 пикселей, чтобы центр ноты находился на координате y
				*/
				window.draw(shape); //отрисовка ноты на экране
			}
		}

		string names[LANES] = { "D", "F", "J", "K" }; //Буквы клавиш для подписи дорожек
		for (int i = 0; i < LANES; i++) //Цикл по всем дорожкам
		{
			Text letter(font, names[i], 24); //Создаём текст с буквой (шрифт, текст, размер)
			letter.setPosition({ START_X + i * LANE_WIDTH + LANE_WIDTH / 2 - 8, TARGET_Y + 25 }); //Ставим букву под линией попадания по центру дорожки (-8 чтобы буква была ровно по центру)
			window.draw(letter); //Рисует букву
		}

		window.display(); //Показывает новый кадр
	}
	return 0;
}