






String str_to_html(const String &str)
{
String res;

for(int i = 0; i < str.length(); i++)
{

if(str[i] != ' ')
res+=str[i];
else
res+="&#32;";



}

return res;
}


void readJson(String filename)
{
  
  File file = SD.open(filename, "r");
  if (file)
  {
   JsonDocument doc;

  // Deserialize the JSON document
  DeserializationError error = deserializeJson(doc, file);
   if (error)
    Serial.println(F("Failed to read file, using default configuration"));

  // Copy values from the JsonDocument to the Config
  temp_box_target = doc["TargetT"];
      // <- destination's capacity

  file.close();
}


}






void writeJson(String filename)
{
  File file = SD.open(filename, "w");
  if (!file)
  {
    Serial.println("Failed to open config file for writing");
    return;
  }
  else
  {
    JsonDocument doc;

  // Set the values in the document
  doc["TargetT"] = temp_box_target;


  // Serialize JSON to file
  if (serializeJson(doc, file) == 0) {
    Serial.println(F("Failed to write to file"));
  }

  // Close the file
  file.close();
  }
}


