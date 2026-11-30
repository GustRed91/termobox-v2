

String HTML_string(){
 
String webpage;
webpage+=("<!DOCTYPE HTML>");
webpage+=("<br><br>");
webpage+=("<html style='text-align:center;'>");
webpage+=("<head>");
webpage+=("<meta http-equiv='Content-Type' content='text/html; charset=utf-8'>");
 
webpage+=("<body>");
webpage+=("<h1 class='red'><em>Настройки</em></h1>");
webpage+=("<h1 class='white'><em>Thermal Pump</em></h1>");

webpage+=("</body>");

webpage+=("<style type='text/css'>");

webpage+=("label {display: inline-block; width: 400px; font-size: 24px;}");
webpage+=("input {font-size: 20px; width: 150px;}");
webpage+=("button {width:300px; height:50px; font-size: 20px; position: relative;}");

webpage+=("@media(max-width: 1080px){");

webpage+=("label {display: inline-block; width: 400px; font-size: 54px;}");
webpage+=("input {font-size: 50px; width: 800px;}");
webpage+=("button {width:650px; height:100px; font-size: 50px; position: relative;}");
webpage+=("h1 {font-size: 80px;}");
webpage+=("p {margin: 25px;}");
webpage+=("}");

webpage+=("</style>");

webpage+=("</head>");


webpage+=("<form method='get' action='setting'>");


webpage+=("<p><label>ssid</label>");
webpage+=("<input id='Time' name= 'ssid'  maxlength = 20 value= " + str_to_html(doc["Time"])+"><label> </label></p>");

webpage+=("<p><label>pass</label>");
webpage+=("<input id='Volt' name= 'pass'  maxlength = 20 value= " + str_to_html(doc["V"])+"><label> </label></p>");

webpage+=("<p><label>Идентификатор объекта</label>");
webpage+=("<input id='id' name= 'id'  maxlength = 20 value= " + str_to_html(doc["id"])+"><label> </label></p>");

webpage+=("<p><label>Установка счётчика обслуживания</label>");
webpage+=("<input id='count' name= 'pass'  maxlength = 20 value= " + str_to_html(doc["count"])+"><label style=' text-align: left;'>час</label></p>");

webpage+=("<p><label>Задержка старта компрессора</label>");
webpage+=("<input id='delay_start' name= 'delay_start'  maxlength = 20 value= " + str_to_html(doc["delay_start"])+"><label style=' text-align: left;'>сек</label></p>");

//************************

webpage+=("<p><label>Тисп</label>");
webpage+=("<input id='t_isp' name= 't_isp'  maxlength = 20 value= " + str_to_html(doc["t_isp"])+"><label style=' text-align: left;'>град</label></p>");





webpage+=("<p><label>Тисп возврат</label>");
webpage+=("<input id='t_isp_max' name= 't_isp_max'  maxlength = 20 value= " + str_to_html(doc["t_isp_max"])+"><label style=' text-align: left;'>град</label></p>");




webpage+=("<br>");




webpage+=("<p><button type='submit'>СОХРАНИТЬ</button></p>");
webpage+=("</form>");


//***********


webpage+=("</form>");
webpage+=("<br><br>");

webpage+=("</html>");
return webpage;
}

