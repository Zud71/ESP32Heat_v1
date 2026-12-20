#pragma once
#include <math.h>

// Сосредоточенная модель: котёл + радиаторы + помещение.
// Параметры соответствуют ТЗ: стальной 20 кВт, 100 л, радиаторы.
struct SimPlant {
  double t_w = 20.0;        // вода системы
  double t_room = 18.0;
  double t_out = -5.0;

  double power_w = 20000.0; // мощность горелки
  double c_w = 418600.0;    // 100 л * 4186 Дж/К
  double ua_rad = 250.0;    // Вт/К вода->комната
  double c_room = 10e6;     // Дж/К теплоёмкость дома
  double ua_house = 150.0;  // Вт/К комната->улица
  double flow_cp = 628.0;   // Вт/К расход через радиаторы (0.15 кг/с)
  double loss_w = 50.0;     // Вт/К потери котла в котельную

  bool mains = true;
  double q_rad = 0.0;

  void step(double dt_s, bool gas, bool pump) {
    bool g = gas && mains;
    bool p = pump && mains;
    double dw = t_w - t_room; if (dw < 0) dw = 0;
    q_rad = p ? ua_rad * dw : 0.0;
    double q_in = g ? power_w : 0.0;
    double q_loss = loss_w * (t_w - 25.0);
    t_w += (q_in - q_rad - q_loss) / c_w * dt_s;
    t_room += (q_rad - ua_house * (t_room - t_out)) / c_room * dt_s;
  }

  double supply() const { return t_w - 0.5; }
  double ret() const { return t_w - q_rad / flow_cp; }
};